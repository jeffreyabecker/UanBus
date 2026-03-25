#pragma once

#include <limits>
#include <stdint.h>
#include <string.h>
#include <type_traits>

#include "PanBusDetail.h"
#include "PanBusRingBuffer.h"

template <uint32_t SerialBaudRate,
          typename TSerial,
          typename TGPIO,
          typename TIdentifier,
          size_t MTU,
          typename TCrc,
          typename TTxQueueFullPolicy = panbus_detail::FailTxQueueFullPolicy,
          typename TLock = panbus_detail::NoopLock,
          typename std::enable_if<panbus_detail::IsValidPanBusConfig<TSerial,
                                                                     TGPIO,
                                                                     TIdentifier,
                                                                     MTU,
                                                                     SerialBaudRate,
                                                                     TCrc,
                                                                     TLock>::value,
                                  int>::type = 0>
class PanBusT
{
public:
    static constexpr uint32_t BaudRate = SerialBaudRate;
    static constexpr size_t IdentifierBytes = sizeof(TIdentifier);
    static constexpr size_t MaxPayloadSize =
        MTU - (1 + 1 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t) + sizeof(TCrc));
    static constexpr TIdentifier BroadcastId =
        std::numeric_limits<TIdentifier>::max();
    typedef TTxQueueFullPolicy TxQueueFullPolicy;
    typedef TLock Lock;
    typedef typename panbus_detail::LockResultType<Lock>::type LockGuard;

    struct ReadResult
    {
        TIdentifier source;
        TIdentifier destination;
        uint8_t flags;
        size_t length;
        size_t bytes_read;
        bool truncated;
    };

    PanBusT(TIdentifier node_id,
            TSerial &serial,
            int driver_enable_pin)
        : serial_(serial),
          gpio_(),
          driver_enable_pin_(driver_enable_pin),
          node_id_(node_id),
                    rx_byte_queue_(),
                    rx_packet_queue_(),
                    tx_frame_queue_(),
          receiving_(false),
          escaping_(false),
          raw_length_(0),
          expected_length_(0),
                    last_rx_byte_us_(0)
    {
                const uint32_t seed_time_us = gpio_.micros();
        setDriverEnabled(false);
                gpio_.randomSeed(static_cast<unsigned long>(seed_time_us) ^
                         static_cast<unsigned long>(node_id_));
    }

    void setNodeId(TIdentifier node_id) { node_id_ = node_id; }

    TIdentifier nodeId() const { return node_id_; }

    void poll()
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return;
        }
        pollLocked();
    }

    bool ingestReceivedByte(uint8_t byte)
    {
        return ingestReceivedByteFromIsr(byte, gpio_.micros());
    }

    bool ingestReceivedByteFromIsr(uint8_t byte, uint32_t timestamp_us)
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }
        return handleReceivedByteLocked(byte, timestamp_us);
    }

    int available()
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return 0;
        }

        pollLocked();
        Packet packet;
        if (!rx_packet_queue_.peek(packet))
        {
            return 0;
        }

        if (packet.length > MaxPayloadSize)
        {
            return -1;
        }

        return static_cast<int>(packet.length);
    }

    bool receive(ReadResult &result, uint8_t *payload_buffer, size_t payload_capacity)
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        pollLocked();
        Packet packet;
        if (!rx_packet_queue_.pop(packet))
        {
            return false;
        }

        result.source = packet.source;
        result.destination = packet.destination;
        result.flags = packet.flags;
        result.length = packet.length;
        result.bytes_read = packet.length < payload_capacity ? packet.length : payload_capacity;
        result.truncated = result.bytes_read != packet.length;

        if (payload_buffer != NULL && result.bytes_read != 0)
        {
            memcpy(payload_buffer, packet.payload, result.bytes_read);
        }

        return true;
    }

    template <size_t PayloadCapacity>
    bool receive(ReadResult &result, uint8_t (&payload_buffer)[PayloadCapacity])
    {
        return receive(result, payload_buffer, PayloadCapacity);
    }

    bool queueSend(TIdentifier destination,
                   const uint8_t *payload,
                   size_t payload_length,
                   uint8_t flags = DefaultFlags)
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        return queueSendLocked(destination, payload, payload_length, flags);
    }

    bool flushQueuedSend()
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        return flushQueuedSendLocked();
    }

    size_t queuedSendCount() const
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return 0;
        }

        return tx_frame_queue_.size();
    }

    bool send(TIdentifier destination,
              const uint8_t *payload,
              size_t payload_length,
              uint8_t flags = DefaultFlags)
    {
        if (payload == NULL || payload_length > MaxPayloadSize)
        {
            return false;
        }

        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        return sendLocked(destination, payload, payload_length, flags);
    }

private:
    bool queueSendLocked(TIdentifier destination,
                         const uint8_t *payload,
                         size_t payload_length,
                         uint8_t flags)
    {
        QueuedFrame frame;
        if (!buildQueuedFrame(destination, payload, payload_length, flags, frame))
        {
            return false;
        }

        if (tx_frame_queue_.push(frame))
        {
            return true;
        }

        return handleFullTransmitQueue(frame);
    }

    bool flushQueuedSendLocked()
    {
        QueuedFrame frame;
        if (!tx_frame_queue_.peek(frame))
        {
            return false;
        }

        for (uint8_t attempt = 0; attempt <= MaxRetries; ++attempt)
        {
            if (!waitForIdleWindowLocked(ChannelAccessTimeoutUs))
            {
                return false;
            }

            const uint16_t backoff_slots = randomBackoffSlots(attempt);
            if (!waitBackoffLocked(backoff_slots))
            {
                continue;
            }

            QueuedFrame queued_frame;
            if (!tx_frame_queue_.peek(queued_frame))
            {
                return false;
            }

            if (!writeQueuedFrameLocked(queued_frame))
            {
                tx_frame_queue_.pop(queued_frame);
                return false;
            }

            tx_frame_queue_.pop(queued_frame);
            return true;
        }

        return false;
    }

    bool sendLocked(TIdentifier destination,
                    const uint8_t *payload,
                    size_t payload_length,
                    uint8_t flags)
    {
        for (uint8_t attempt = 0; attempt <= MaxRetries; ++attempt)
        {
            if (!waitForIdleWindowLocked(ChannelAccessTimeoutUs))
            {
                return false;
            }

            const uint16_t backoff_slots = randomBackoffSlots(attempt);
            if (!waitBackoffLocked(backoff_slots))
            {
                continue;
            }

            return writeFrameLocked(destination, payload, payload_length, flags);
        }

        return false;
    }

    void pollLocked()
    {
        processCompletedReceiveFramesLocked();
        if (receiving_ && elapsedMicros(last_rx_byte_us_) > ReceiveTimeoutUs)
        {
            resetReceiverLocked();
        }
        pumpReceiveLocked();
        processCompletedReceiveFramesLocked();
    }

    static constexpr uint8_t FrameDelimiter = 0x7E;
    static constexpr uint8_t EscapeByte = 0x7D;
    static constexpr uint8_t EscapeXor = 0x20;
    static constexpr uint8_t ProtocolVersion = 1;
    static constexpr uint8_t DefaultFlags = 0;
    static constexpr uint32_t CharacterTimeUs =
        (10000000UL + BaudRate - 1U) / BaudRate;
    static constexpr uint32_t TurnaroundTimeUs = CharacterTimeUs;
    static constexpr uint32_t InterframeGapUs = CharacterTimeUs * 4U;
    static constexpr uint32_t SlotTimeUs = CharacterTimeUs * 4U;
    static constexpr uint32_t ReceiveTimeoutUs = CharacterTimeUs * 8U;
    static constexpr uint32_t ChannelAccessTimeoutUs = CharacterTimeUs * 128U;
    static constexpr uint16_t MaxBackoffSlots = 16U;
    static constexpr uint8_t MaxRetries = 4U;
    static constexpr size_t MaxReceiveByteQueueDepth = 1U + (MTU * 2U);
    static constexpr size_t MaxReceiveQueueDepth = 2U;
    static constexpr size_t MaxTransmitQueueDepth = 2U;
    static constexpr size_t HeaderSize =
        1 + 1 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t);
    static constexpr size_t FrameOverhead = HeaderSize + sizeof(TCrc);

    struct Packet
    {
        TIdentifier source;
        TIdentifier destination;
        uint8_t flags;
        size_t length;
        uint8_t payload[MaxPayloadSize];
    };

    struct CompletedFrame
    {
        size_t length;
        uint8_t raw_frame[MTU];
    };

    struct QueuedFrame
    {
        size_t encoded_length;
        uint8_t wire_frame[1 + (MTU * 2U)];
    };

    uint32_t elapsedMicros(uint32_t start_us) const
    {
        return static_cast<uint32_t>(gpio_.micros() - start_us);
    }

    static constexpr uint32_t ceilDivide(uint32_t numerator, uint32_t denominator)
    {
        return (numerator + denominator - 1U) / denominator;
    }

    size_t pumpReceiveLocked()
    {
        size_t bytes_read = 0;

        while (serial_.available() > 0)
        {
            if (rx_byte_queue_.full())
            {
                drainReceiveByteQueueLocked();
                if (rx_byte_queue_.full())
                {
                    break;
                }
            }

            uint8_t byte = 0;
            if (serial_.readBytes(&byte, 1) != 1)
            {
                break;
            }

            ++bytes_read;
            if (!queueReceivedByteLocked(byte))
            {
                break;
            }
        }

        drainReceiveByteQueueLocked();

        return bytes_read;
    }

    bool queueReceivedByteLocked(uint8_t byte)
    {
        return rx_byte_queue_.push(byte);
    }

    void drainReceiveByteQueueLocked()
    {
        uint8_t byte = 0;
        while (rx_byte_queue_.pop(byte))
        {
            handleReceivedByteLocked(byte, gpio_.micros());
        }
    }

    bool handleReceivedByteLocked(uint8_t byte, uint32_t timestamp_us)
    {
        if (byte == FrameDelimiter)
        {
            receiving_ = true;
            escaping_ = false;
            raw_length_ = 0;
            expected_length_ = 0;
            last_rx_byte_us_ = timestamp_us;
            return true;
        }

        if (!receiving_)
        {
            return true;
        }

        if (escaping_)
        {
            byte ^= EscapeXor;
            escaping_ = false;
        }
        else if (byte == EscapeByte)
        {
            escaping_ = true;
            return true;
        }

        last_rx_byte_us_ = timestamp_us;

        if (raw_length_ >= MTU)
        {
            resetReceiverLocked();
            return true;
        }

        rx_raw_buffer_[raw_length_++] = byte;

        if (expected_length_ == 0 && raw_length_ >= HeaderSize)
        {
            const size_t payload_offset = payloadOffset();
            const uint16_t payload_length =
                readLittleEndian<uint16_t>(&rx_raw_buffer_[payload_offset - sizeof(uint16_t)]);

            if (payload_length > MaxPayloadSize)
            {
                resetReceiverLocked();
                return true;
            }

            expected_length_ = HeaderSize + payload_length + sizeof(TCrc);
            if (expected_length_ > MTU)
            {
                resetReceiverLocked();
                return true;
            }
        }

        if (expected_length_ != 0 && raw_length_ == expected_length_)
        {
            const bool queued = queueCompletedFrameLocked();
            resetReceiverLocked();
            return queued;
        }

        return true;
    }

    bool queueCompletedFrameLocked()
    {
        CompletedFrame frame;
        frame.length = raw_length_;
        if (frame.length != 0)
        {
            memcpy(frame.raw_frame, rx_raw_buffer_, frame.length);
        }

        return rx_completed_frame_queue_.push(frame);
    }

    void processCompletedReceiveFramesLocked()
    {
        CompletedFrame frame;
        size_t available_packet_slots =
            rx_packet_queue_.empty() ? MaxReceiveQueueDepth : 0U;

        while (rx_completed_frame_queue_.pop(frame))
        {
            tryCommitReceivedFrameLocked(frame, available_packet_slots);
        }
    }

    void tryCommitReceivedFrameLocked(const CompletedFrame &frame,
                                      size_t &available_packet_slots)
    {
        if (frame.length < FrameOverhead)
        {
            return;
        }

        const uint8_t *raw_frame = frame.raw_frame;
        if (raw_frame[0] != ProtocolVersion)
        {
            return;
        }

        const size_t crc_offset = frame.length - sizeof(TCrc);
        const TCrc expected_crc = readLittleEndian<TCrc>(&raw_frame[crc_offset]);
        const TCrc computed_crc = computeCrc(raw_frame, crc_offset);
        if (computed_crc != expected_crc)
        {
            return;
        }

        const size_t source_offset = 2;
        const size_t destination_offset = source_offset + IdentifierBytes;
        const size_t length_offset = destination_offset + IdentifierBytes;
        const size_t payload_offset = length_offset + sizeof(uint16_t);
        const uint16_t payload_length =
            readLittleEndian<uint16_t>(&raw_frame[length_offset]);
        const TIdentifier source = readLittleEndian<TIdentifier>(&raw_frame[source_offset]);
        const TIdentifier destination =
            readLittleEndian<TIdentifier>(&raw_frame[destination_offset]);

        if (source == node_id_)
        {
            return;
        }

        if (destination != node_id_ && destination != BroadcastId)
        {
            return;
        }

        if (available_packet_slots == 0)
        {
            return;
        }

        Packet packet;
        packet.source = source;
        packet.destination = destination;
        packet.flags = raw_frame[1];
        packet.length = payload_length;
        if (payload_length != 0)
        {
            memcpy(packet.payload, &raw_frame[payload_offset], payload_length);
        }

        rx_packet_queue_.push(packet);
        --available_packet_slots;
    }

    bool waitForIdleWindowLocked(uint32_t timeout_us)
    {
        const uint32_t start_us = gpio_.micros();
        uint32_t idle_since_us = gpio_.micros();

        while (elapsedMicros(start_us) < timeout_us)
        {
            const size_t bytes_seen = pumpReceiveLocked();
            if (bytes_seen != 0 || serial_.available() > 0)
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

    bool waitBackoffLocked(uint16_t backoff_slots)
    {
        const uint32_t backoff_start_us = gpio_.micros();
        const uint32_t total_backoff_us =
            static_cast<uint32_t>(backoff_slots) * SlotTimeUs;

        while (elapsedMicros(backoff_start_us) < total_backoff_us)
        {
            if (pumpReceiveLocked() != 0 || serial_.available() > 0)
            {
                return false;
            }
        }

        return true;
    }

    bool buildQueuedFrame(TIdentifier destination,
                          const uint8_t *payload,
                          size_t payload_length,
                          uint8_t flags,
                          QueuedFrame &frame)
    {
        const size_t raw_length =
            buildRawFrame(destination, payload, payload_length, flags, tx_raw_buffer_);
        if (raw_length == 0)
        {
            return false;
        }

        frame.encoded_length = encodeFrame(tx_raw_buffer_, raw_length, frame.wire_frame);
        return true;
    }

    bool writeQueuedFrameLocked(const QueuedFrame &frame)
    {
        setDriverEnabled(true);
        gpio_.delayMicroseconds(TurnaroundTimeUs);
        const size_t bytes_written = serial_.write(frame.wire_frame, frame.encoded_length);
        flushSerial(serial_, 0);
        if (bytes_written == frame.encoded_length)
        {
            gpio_.delayMicroseconds(TurnaroundTimeUs);
        }
        else
        {
            const uint32_t wire_time_us =
                frameWireTimeUs(frame.encoded_length) + TurnaroundTimeUs;
            gpio_.delayMicroseconds(wire_time_us);
        }
        setDriverEnabled(false);

        return bytes_written == frame.encoded_length;
    }

    bool handleFullTransmitQueue(const QueuedFrame &frame)
    {
        return TxQueueFullPolicy::template onFull<PanBusRingBuffer<QueuedFrame, MaxTransmitQueueDepth>,
                                                  QueuedFrame>(tx_frame_queue_, frame);
    }

    bool writeFrameLocked(TIdentifier destination,
                          const uint8_t *payload,
                          size_t payload_length,
                          uint8_t flags)
    {
        QueuedFrame frame;
        if (!buildQueuedFrame(destination, payload, payload_length, flags, frame))
        {
            return false;
        }

        return writeQueuedFrameLocked(frame);
    }

    size_t buildRawFrame(TIdentifier destination,
                         const uint8_t *payload,
                         size_t payload_length,
                         uint8_t flags,
                         uint8_t *raw_frame)
    {
        if (payload_length > MaxPayloadSize)
        {
            return 0;
        }

        const size_t source_offset = 2;
        const size_t destination_offset = source_offset + IdentifierBytes;
        const size_t length_offset = destination_offset + IdentifierBytes;
        const size_t payload_offset = length_offset + sizeof(uint16_t);

        raw_frame[0] = ProtocolVersion;
        raw_frame[1] = flags;
        writeLittleEndian(raw_frame + source_offset, node_id_);
        writeLittleEndian(raw_frame + destination_offset, destination);
        writeLittleEndian(raw_frame + length_offset,
                          static_cast<uint16_t>(payload_length));
        if (payload_length != 0)
        {
            memcpy(raw_frame + payload_offset, payload, payload_length);
        }

        const size_t crc_offset = payload_offset + payload_length;
        const TCrc crc = computeCrc(raw_frame, crc_offset);
        writeLittleEndian(raw_frame + crc_offset, crc);
        return crc_offset + sizeof(TCrc);
    }

    size_t encodeFrame(const uint8_t *raw_frame,
                       size_t raw_length,
                       uint8_t *wire_frame) const
    {
        size_t encoded_length = 0;
        wire_frame[encoded_length++] = FrameDelimiter;

        for (size_t index = 0; index < raw_length; ++index)
        {
            const uint8_t byte = raw_frame[index];
            if (byte == FrameDelimiter || byte == EscapeByte)
            {
                wire_frame[encoded_length++] = EscapeByte;
                wire_frame[encoded_length++] = byte ^ EscapeXor;
            }
            else
            {
                wire_frame[encoded_length++] = byte;
            }
        }

        return encoded_length;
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

    uint32_t frameWireTimeUs(size_t encoded_length) const
    {
        const uint32_t bits = static_cast<uint32_t>(encoded_length) * 10U;
        return ceilDivide(bits * 1000000UL, BaudRate);
    }

    void resetReceiverLocked()
    {
        receiving_ = false;
        escaping_ = false;
        raw_length_ = 0;
        expected_length_ = 0;
    }

    size_t payloadOffset() const
    {
        return 2 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t);
    }

    template <typename TValue>
    static void writeLittleEndian(uint8_t *buffer, TValue value)
    {
        typedef typename std::make_unsigned<TValue>::type UnsignedValue;
        UnsignedValue raw_value = static_cast<UnsignedValue>(value);
        for (size_t index = 0; index < sizeof(TValue); ++index)
        {
            buffer[index] = static_cast<uint8_t>(raw_value & 0xFFU);
            raw_value = static_cast<UnsignedValue>(raw_value >> 8U);
        }
    }

    template <typename TValue>
    static TValue readLittleEndian(const uint8_t *buffer)
    {
        typedef typename std::make_unsigned<TValue>::type UnsignedValue;
        UnsignedValue raw_value = 0;
        for (size_t index = 0; index < sizeof(TValue); ++index)
        {
            raw_value |= static_cast<UnsignedValue>(buffer[index]) << (index * 8U);
        }
        return static_cast<TValue>(raw_value);
    }

    static uint32_t crcPolynomial()
    {
        switch (sizeof(TCrc))
        {
        case 1:
            return 0x07U;
        case 2:
            return 0x1021U;
        case 4:
            return 0x04C11DB7UL;
        default:
            return 0x1021U;
        }
    }

    static TCrc computeCrc(const uint8_t *data, size_t length)
    {
        const uint32_t width = static_cast<uint32_t>(sizeof(TCrc) * 8U);
        const uint64_t top_bit = 1ULL << (width - 1U);
        const uint64_t mask = (1ULL << width) - 1ULL;
        uint64_t crc = mask;
        const uint64_t polynomial = crcPolynomial();

        for (size_t index = 0; index < length; ++index)
        {
            crc ^= static_cast<uint64_t>(data[index]) << (width - 8U);
            for (uint8_t bit = 0; bit < 8U; ++bit)
            {
                if ((crc & top_bit) != 0U)
                {
                    crc = (crc << 1U) ^ polynomial;
                }
                else
                {
                    crc <<= 1U;
                }
                crc &= mask;
            }
        }

        return static_cast<TCrc>(crc & mask);
    }

    int readPin(int pin) { return gpio_.digitalRead(pin); }

    template <typename TGpioImpl>
    static auto writePin(TGpioImpl &gpio, int pin, int level, int)
        -> decltype(gpio.digitalWrite(pin, level), void())
    {
        gpio.digitalWrite(pin, level);
    }

    template <typename TGpioImpl>
    static auto writePin(TGpioImpl &gpio, int, int level, long)
        -> decltype(gpio.digitalWrite(level), void())
    {
        gpio.digitalWrite(level);
    }

    void setDriverEnabled(bool enabled)
    {
        const int target_level = enabled ? gpio_.high() : gpio_.low();
        if (readPin(driver_enable_pin_) == target_level)
        {
            return;
        }
        writePin(gpio_, driver_enable_pin_, target_level, 0);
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
    mutable Lock lock_;
    int driver_enable_pin_;
    TIdentifier node_id_;
    PanBusRingBuffer<uint8_t, MaxReceiveByteQueueDepth> rx_byte_queue_;
    PanBusRingBuffer<CompletedFrame, MaxReceiveQueueDepth> rx_completed_frame_queue_;
    PanBusRingBuffer<Packet, MaxReceiveQueueDepth> rx_packet_queue_;
    PanBusRingBuffer<QueuedFrame, MaxTransmitQueueDepth> tx_frame_queue_;
    bool receiving_;
    bool escaping_;
    size_t raw_length_;
    size_t expected_length_;
    uint32_t last_rx_byte_us_;
    uint8_t rx_raw_buffer_[MTU];
    uint8_t tx_raw_buffer_[MTU];
};
