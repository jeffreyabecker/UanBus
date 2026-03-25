#pragma once

#include <limits>
#include <stdint.h>
#include <string.h>
#include <type_traits>

#include "UanBusDetail.h"
#include "UanBusRingBuffer.h"

template <uint32_t SerialBaudRate,
          typename TSerial,
          typename TGPIO,
          typename TIdentifier,
          size_t MTU,
          typename TCrc,
          typename TTxQueueFullPolicy = uanbus_detail::FailTxQueueFullPolicy,
          typename TLock = uanbus_detail::NoopLock,
          size_t ReceiveQueueDepth = 2U,
          size_t TransmitQueueDepth = 2U,
          typename std::enable_if<uanbus_detail::IsValidUanBusConfig<TSerial,
                                                                     TGPIO,
                                                                     TIdentifier,
                                                                     MTU,
                                                                     SerialBaudRate,
                                                                     TCrc,
                                                                     TLock>::value,
                                  int>::type = 0>
class UanBusT
{
public:
    static constexpr uint32_t BaudRate = SerialBaudRate;
    static constexpr size_t IdentifierBytes = sizeof(TIdentifier);
    static constexpr size_t MaxPayloadSize =
        MTU - (1 + 1 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t) + sizeof(TCrc));
    static constexpr TIdentifier BroadcastId =
        std::numeric_limits<TIdentifier>::max();
    static constexpr uint8_t NoSequence = 0;
    using TxQueueFullPolicy = TTxQueueFullPolicy;
    using Lock = TLock;
    using LockGuard = typename uanbus_detail::LockResultType<Lock>::type;

    struct PacketView
    {
        TIdentifier source;
        TIdentifier destination;
        uint8_t sequence;
        size_t length;
        const uint8_t *payload;
    };

    struct Packet
    {
        static constexpr size_t PayloadCapacity = MaxPayloadSize;

        TIdentifier source;
        TIdentifier destination;
        uint8_t sequence;
        size_t length;
        uint8_t payload[MaxPayloadSize];
    };

    struct RawReceiveFrame
    {
        size_t length;
        uint8_t raw_frame[MTU];
    };

    UanBusT(TIdentifier node_id,
            TSerial &serial,
            int driver_enable_pin)
        : serial_(serial),
          gpio_(),
          driver_enable_pin_(driver_enable_pin),
          node_id_(node_id),
          rx_frame_queue_(),
          tx_packet_queue_(),
                    rx_active_frame_(NULL),
          rx_frame_admission_slots_(0),
          receiving_(false),
          escaping_(false),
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
        if (!tryPeekReceivedPacketLocked(packet))
        {
            return 0;
        }

        if (packet.length > MaxPayloadSize)
        {
            return -1;
        }

        return static_cast<int>(packet.length);
    }

    bool receive(PacketView &packet, uint8_t *payload_buffer, size_t payload_capacity)
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        pollLocked();
        Packet packet_data;
        if (!tryPopReceivedPacketLocked(packet_data))
        {
            return false;
        }

        packet.source = packet_data.source;
        packet.destination = packet_data.destination;
        packet.sequence = packet_data.sequence;
        packet.length = packet_data.length;
        packet.payload = payload_buffer;

        const size_t bytes_to_copy =
            payload_buffer != NULL && payload_capacity < packet_data.length ? payload_capacity : packet_data.length;
        if (bytes_to_copy != 0)
        {
            memcpy(payload_buffer, packet_data.payload, bytes_to_copy);
        }

        return true;
    }

    template <size_t PayloadCapacity>
    bool receive(PacketView &packet, uint8_t (&payload_buffer)[PayloadCapacity])
    {
        return receive(packet, payload_buffer, PayloadCapacity);
    }

    bool queueSend(TIdentifier destination,
                   const uint8_t *payload,
                   size_t payload_length,
                   uint8_t sequence = DefaultSequence)
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        return queueSendLocked(destination, payload, payload_length, sequence);
    }

    bool queueSend(const Packet &packet)
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        return queueSendLocked(packet);
    }

    bool queueSend(const PacketView &packet)
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        return queueSendLocked(packet);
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

        return tx_packet_queue_.size();
    }

    bool send(TIdentifier destination,
              const uint8_t *payload,
              size_t payload_length,
              uint8_t sequence = DefaultSequence)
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

        return sendLocked(destination, payload, payload_length, sequence);
    }

    bool send(const PacketView &packet)
    {
        LockGuard lock = lock_.lock();
        if (!lock.acquired())
        {
            return false;
        }

        return sendLocked(packet);
    }

private:
    bool queueSendLocked(TIdentifier destination,
                         const uint8_t *payload,
                         size_t payload_length,
                         uint8_t sequence)
    {
        Packet packet;
        if (!buildTransmitPacket(destination, payload, payload_length, sequence, packet))
        {
            return false;
        }

        if (tx_packet_queue_.push(packet))
        {
            return true;
        }

        return handleFullTransmitQueue(packet);
    }

    bool queueSendLocked(const Packet &packet)
    {
        Packet queued_packet;
        if (!copyTransmitPacket(packet, queued_packet))
        {
            return false;
        }

        if (tx_packet_queue_.push(queued_packet))
        {
            return true;
        }

        return handleFullTransmitQueue(queued_packet);
    }

    bool queueSendLocked(const PacketView &packet)
    {
        Packet queued_packet;
        if (!copyTransmitPacket(packet, queued_packet))
        {
            return false;
        }

        if (tx_packet_queue_.push(queued_packet))
        {
            return true;
        }

        return handleFullTransmitQueue(queued_packet);
    }

    bool flushQueuedSendLocked()
    {
        Packet packet;
        if (!tx_packet_queue_.peek(packet))
        {
            return false;
        }

        if (!transmitPacketLocked(packet))
        {
            Packet discarded_packet;
            tx_packet_queue_.pop(discarded_packet);
            return false;
        }

        Packet flushed_packet;
        return tx_packet_queue_.pop(flushed_packet);
    }

    bool sendLocked(TIdentifier destination,
                    const uint8_t *payload,
                    size_t payload_length,
                    uint8_t sequence)
    {
        Packet packet;
        if (!buildTransmitPacket(destination, payload, payload_length, sequence, packet))
        {
            return false;
        }

        return transmitPacketLocked(packet);
    }

    bool sendLocked(const PacketView &packet)
    {
        Packet owned_packet;
        if (!copyTransmitPacket(packet, owned_packet))
        {
            return false;
        }

        return transmitPacketLocked(owned_packet);
    }

    bool transmitPacketLocked(const Packet &packet)
    {
        size_t encoded_length = 0;
        uint8_t wire_frame[MaxEncodedFrameSize];
        if (!encodeTransmitPacket(packet, wire_frame, encoded_length))
        {
            return false;
        }

        return transmitEncodedFrameLocked(wire_frame, encoded_length);
    }

    bool transmitEncodedFrameLocked(const uint8_t *wire_frame, size_t encoded_length)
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

            return emitEncodedFrameLocked(wire_frame, encoded_length);
        }

        return false;
    }

    void pollLocked()
    {
        closeReceiveAdmissionWindowLocked();
        if (receiving_ && elapsedMicros(last_rx_byte_us_) > ReceiveTimeoutUs)
        {
            resetReceiverLocked();
        }
        pumpReceiveLocked();
        closeReceiveAdmissionWindowLocked();
    }

    static constexpr uint8_t FrameDelimiter = 0x7E;
    static constexpr uint8_t EscapeByte = 0x7D;
    static constexpr uint8_t EscapeXor = 0x20;
    static constexpr uint8_t ProtocolVersion = 1;
    static constexpr uint8_t DefaultSequence = NoSequence;
    static constexpr uint32_t CharacterTimeUs =
        (10000000UL + BaudRate - 1U) / BaudRate;
    static constexpr uint32_t TurnaroundTimeUs = CharacterTimeUs;
    static constexpr uint32_t InterframeGapUs = CharacterTimeUs * 4U;
    static constexpr uint32_t SlotTimeUs = CharacterTimeUs * 4U;
    static constexpr uint32_t ReceiveTimeoutUs = CharacterTimeUs * 8U;
    static constexpr uint32_t ChannelAccessTimeoutUs = CharacterTimeUs * 128U;
    static constexpr uint16_t MaxBackoffSlots = 16U;
    static constexpr uint8_t MaxRetries = 4U;
    static constexpr size_t MaxReceiveQueueDepth = ReceiveQueueDepth;
    static constexpr size_t MaxTransmitQueueDepth = TransmitQueueDepth;
    static constexpr size_t MaxEncodedFrameSize = 1 + (MTU * 2U);
    static constexpr size_t HeaderSize =
        1 + 1 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t);
    static constexpr size_t FrameOverhead = HeaderSize + sizeof(TCrc);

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
            uint8_t byte = 0;
            if (serial_.readBytes(&byte, 1) != 1)
            {
                break;
            }

            ++bytes_read;
            if (!handleReceivedByteLocked(byte, gpio_.micros()))
            {
                break;
            }
        }

        return bytes_read;
    }

    bool handleReceivedByteLocked(uint8_t byte, uint32_t timestamp_us)
    {
        if (byte == FrameDelimiter)
        {
            resetReceiverLocked();
            beginReceiveFrameLocked(timestamp_us);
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

        if (rx_active_frame_ == NULL || rx_active_frame_->length >= MTU)
        {
            resetReceiverLocked();
            return true;
        }

        RawReceiveFrame &frame = *rx_active_frame_;
        frame.raw_frame[frame.length++] = byte;

        if (expected_length_ == 0 && frame.length >= HeaderSize)
        {
            const size_t payload_offset = payloadOffset();
            const uint16_t payload_length =
                readLittleEndian<uint16_t>(&frame.raw_frame[payload_offset - sizeof(uint16_t)]);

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

        if (expected_length_ != 0 && frame.length == expected_length_)
        {
            const bool queued = queueReceivedFrameLocked();
            resetReceiverLocked();
            return queued;
        }

        return true;
    }

    bool queueReceivedFrameLocked()
    {
        if (rx_active_frame_ == NULL)
        {
            return false;
        }

        if (!rx_frame_queue_.commitReservedTail())
        {
            rx_frame_admission_slots_ = 0;
            return false;
        }

        rx_active_frame_ = NULL;
        --rx_frame_admission_slots_;
        return true;
    }

    void beginReceiveFrameLocked(uint32_t timestamp_us)
    {
        if (rx_frame_admission_slots_ == 0)
        {
            if (!rx_frame_queue_.empty())
            {
                return;
            }

            rx_frame_admission_slots_ = MaxReceiveQueueDepth;
        }

        RawReceiveFrame *frame = NULL;
        if (!rx_frame_queue_.reserveTail(frame))
        {
            rx_frame_admission_slots_ = 0;
            return;
        }

        frame->length = 0;
        rx_active_frame_ = frame;
        receiving_ = true;
        escaping_ = false;
        expected_length_ = 0;
        last_rx_byte_us_ = timestamp_us;
    }

    void closeReceiveAdmissionWindowLocked()
    {
        if (!rx_frame_queue_.empty())
        {
            rx_frame_admission_slots_ = 0;
        }
    }

    bool tryPeekReceivedPacketLocked(Packet &packet)
    {
        RawReceiveFrame frame;
        while (rx_frame_queue_.peek(frame))
        {
            if (decodeReceivedPacket(frame, packet))
            {
                return true;
            }

            rx_frame_queue_.pop(frame);
        }

        return false;
    }

    bool tryPopReceivedPacketLocked(Packet &packet)
    {
        RawReceiveFrame frame;
        while (rx_frame_queue_.pop(frame))
        {
            if (decodeReceivedPacket(frame, packet))
            {
                return true;
            }
        }

        return false;
    }

    bool decodeReceivedPacket(const RawReceiveFrame &frame,
                              Packet &packet) const
    {
        if (frame.length < FrameOverhead)
        {
            return false;
        }

        const uint8_t *raw_frame = frame.raw_frame;
        if (raw_frame[0] != ProtocolVersion)
        {
            return false;
        }

        const size_t crc_offset = frame.length - sizeof(TCrc);
        const TCrc expected_crc = readLittleEndian<TCrc>(&raw_frame[crc_offset]);
        const TCrc computed_crc = computeCrc(raw_frame, crc_offset);
        if (computed_crc != expected_crc)
        {
            return false;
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
            return false;
        }

        if (destination != node_id_ && destination != BroadcastId)
        {
            return false;
        }

        packet.source = source;
        packet.destination = destination;
        packet.sequence = raw_frame[1];
        packet.length = payload_length;
        if (payload_length != 0)
        {
            memcpy(packet.payload, &raw_frame[payload_offset], payload_length);
        }

        return true;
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

    bool buildTransmitPacket(TIdentifier destination,
                             const uint8_t *payload,
                             size_t payload_length,
                             uint8_t sequence,
                             Packet &packet) const
    {
        if (payload == NULL || payload_length > MaxPayloadSize)
        {
            return false;
        }

        packet.source = node_id_;
        packet.destination = destination;
        packet.sequence = sequence;
        packet.length = payload_length;
        if (payload_length != 0)
        {
            memcpy(packet.payload, payload, payload_length);
        }

        return true;
    }

    bool copyTransmitPacket(const Packet &input, Packet &packet) const
    {
        if (input.length > MaxPayloadSize)
        {
            return false;
        }

        packet.source = node_id_;
        packet.destination = input.destination;
        packet.sequence = input.sequence;
        packet.length = input.length;
        if (packet.length != 0)
        {
            memcpy(packet.payload, input.payload, packet.length);
        }

        return true;
    }

    bool copyTransmitPacket(const PacketView &input, Packet &packet) const
    {
        if (input.length > MaxPayloadSize)
        {
            return false;
        }

        if (input.length != 0 && input.payload == NULL)
        {
            return false;
        }

        packet.source = node_id_;
        packet.destination = input.destination;
        packet.sequence = input.sequence;
        packet.length = input.length;
        if (packet.length != 0)
        {
            memcpy(packet.payload, input.payload, packet.length);
        }

        return true;
    }

    bool encodeTransmitPacket(const Packet &packet,
                              uint8_t *wire_frame,
                              size_t &encoded_length)
    {
        if (packet.length > MaxPayloadSize)
        {
            return false;
        }

        encoded_length = 0;
        if (!appendEncodedByte(wire_frame, encoded_length, FrameDelimiter))
        {
            return false;
        }

        uint64_t crc = initialCrcValue();
        if (!appendEncodedCrcByte(wire_frame, encoded_length, crc, ProtocolVersion) ||
            !appendEncodedCrcByte(wire_frame, encoded_length, crc, packet.sequence) ||
            !appendEncodedLittleEndianValue(wire_frame, encoded_length, crc, packet.source) ||
            !appendEncodedLittleEndianValue(wire_frame, encoded_length, crc, packet.destination) ||
            !appendEncodedLittleEndianValue(wire_frame, encoded_length, crc, static_cast<uint16_t>(packet.length)))
        {
            return false;
        }

        for (size_t index = 0; index < packet.length; ++index)
        {
            if (!appendEncodedCrcByte(wire_frame, encoded_length, crc, packet.payload[index]))
            {
                return false;
            }
        }

        const TCrc frame_crc = finalizeCrcValue(crc);
        if (!appendEncodedLittleEndianValue(wire_frame, encoded_length, frame_crc))
        {
            return false;
        }

        return true;
    }

    bool emitEncodedFrameLocked(const uint8_t *wire_frame, size_t encoded_length)
    {
        setDriverEnabled(true);
        gpio_.delayMicroseconds(TurnaroundTimeUs);
        const size_t bytes_written = serial_.write(wire_frame, encoded_length);
        flushSerial(serial_, 0);
        if (bytes_written == encoded_length)
        {
            gpio_.delayMicroseconds(TurnaroundTimeUs);
        }
        else
        {
            const uint32_t wire_time_us =
                frameWireTimeUs(encoded_length) + TurnaroundTimeUs;
            gpio_.delayMicroseconds(wire_time_us);
        }
        setDriverEnabled(false);

        return bytes_written == encoded_length;
    }

    bool handleFullTransmitQueue(const Packet &packet)
    {
        return TxQueueFullPolicy::template onFull<UanBusRingBuffer<Packet, MaxTransmitQueueDepth>,
                                                  Packet>(tx_packet_queue_, packet);
    }

    bool appendEncodedByte(uint8_t *wire_frame, size_t &encoded_length, uint8_t byte) const
    {
        if (encoded_length >= MaxEncodedFrameSize)
        {
            return false;
        }

        wire_frame[encoded_length++] = byte;
        return true;
    }

    bool appendEscapedPayloadByte(uint8_t *wire_frame, size_t &encoded_length, uint8_t byte) const
    {
        if (byte == FrameDelimiter || byte == EscapeByte)
        {
            return appendEncodedByte(wire_frame, encoded_length, EscapeByte) &&
                   appendEncodedByte(wire_frame, encoded_length, static_cast<uint8_t>(byte ^ EscapeXor));
        }

        return appendEncodedByte(wire_frame, encoded_length, byte);
    }

    bool appendEncodedCrcByte(uint8_t *wire_frame,
                              size_t &encoded_length,
                              uint64_t &crc,
                              uint8_t byte) const
    {
        crc = updateCrcByte(crc, byte);
        return appendEscapedPayloadByte(wire_frame, encoded_length, byte);
    }

    template <typename TValue>
    bool appendEncodedLittleEndianValue(uint8_t *wire_frame,
                                        size_t &encoded_length,
                                        TValue value) const
    {
        using UnsignedValue = typename std::make_unsigned<TValue>::type;
        UnsignedValue raw_value = static_cast<UnsignedValue>(value);
        for (size_t index = 0; index < sizeof(TValue); ++index)
        {
            if (!appendEscapedPayloadByte(wire_frame,
                                          encoded_length,
                                          static_cast<uint8_t>(raw_value & 0xFFU)))
            {
                return false;
            }
            raw_value = static_cast<UnsignedValue>(raw_value >> 8U);
        }

        return true;
    }

    template <typename TValue>
    bool appendEncodedLittleEndianValue(uint8_t *wire_frame,
                                        size_t &encoded_length,
                                        uint64_t &crc,
                                        TValue value) const
    {
        using UnsignedValue = typename std::make_unsigned<TValue>::type;
        UnsignedValue raw_value = static_cast<UnsignedValue>(value);
        for (size_t index = 0; index < sizeof(TValue); ++index)
        {
            const uint8_t byte = static_cast<uint8_t>(raw_value & 0xFFU);
            if (!appendEncodedCrcByte(wire_frame, encoded_length, crc, byte))
            {
                return false;
            }
            raw_value = static_cast<UnsignedValue>(raw_value >> 8U);
        }

        return true;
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
        if (rx_active_frame_ != NULL)
        {
            rx_frame_queue_.discardReservedTail();
            rx_active_frame_ = NULL;
        }

        receiving_ = false;
        escaping_ = false;
        expected_length_ = 0;
    }

    size_t payloadOffset() const
    {
        return 2 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t);
    }

    template <typename TValue>
    static void writeLittleEndian(uint8_t *buffer, TValue value)
    {
        using UnsignedValue = typename std::make_unsigned<TValue>::type;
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
        using UnsignedValue = typename std::make_unsigned<TValue>::type;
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

    static uint64_t crcMaskValue()
    {
        const uint32_t width = static_cast<uint32_t>(sizeof(TCrc) * 8U);
        return (1ULL << width) - 1ULL;
    }

    static uint64_t initialCrcValue()
    {
        return crcMaskValue();
    }

    static uint64_t updateCrcByte(uint64_t crc, uint8_t byte)
    {
        const uint32_t width = static_cast<uint32_t>(sizeof(TCrc) * 8U);
        const uint64_t top_bit = 1ULL << (width - 1U);
        const uint64_t mask = crcMaskValue();
        const uint64_t polynomial = crcPolynomial();

        crc ^= static_cast<uint64_t>(byte) << (width - 8U);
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

        return crc;
    }

    static TCrc finalizeCrcValue(uint64_t crc)
    {
        return static_cast<TCrc>(crc & crcMaskValue());
    }

    static TCrc computeCrc(const uint8_t *data, size_t length)
    {
        uint64_t crc = initialCrcValue();

        for (size_t index = 0; index < length; ++index)
        {
            crc = updateCrcByte(crc, data[index]);
        }

        return finalizeCrcValue(crc);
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
    UanBusRingBuffer<RawReceiveFrame, MaxReceiveQueueDepth> rx_frame_queue_;
    UanBusRingBuffer<Packet, MaxTransmitQueueDepth> tx_packet_queue_;
    RawReceiveFrame *rx_active_frame_;
    size_t rx_frame_admission_slots_;
    bool receiving_;
    bool escaping_;
    size_t expected_length_;
    uint32_t last_rx_byte_us_;
};
