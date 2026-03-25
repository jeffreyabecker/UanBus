#pragma once

#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <type_traits>

namespace uanbus_detail
{
    template <typename TIdentifier>
    struct UanBusPacketView
    {
        TIdentifier source;
        TIdentifier destination;
        uint8_t sequence;
        size_t length;
        const uint8_t *payload;
    };

    template <typename TIdentifier, size_t TPayloadCapacity>
    struct UanBusPacket
    {
        static constexpr size_t PayloadCapacity = TPayloadCapacity;

        TIdentifier source;
        TIdentifier destination;
        uint8_t sequence;
        size_t length;
        uint8_t payload[TPayloadCapacity];
    };

    template <typename TIdentifier,
              size_t MTU,
              typename TCrc>
    class UanBusCore
    {
    public:
        static constexpr size_t IdentifierBytes = sizeof(TIdentifier);
        static constexpr size_t MaxPayloadSize =
            MTU - (1 + 1 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t) + sizeof(TCrc));
        static constexpr TIdentifier BroadcastId =
            std::numeric_limits<TIdentifier>::max();
        static constexpr uint8_t NoSequence = 0;
        static constexpr size_t MaxEncodedFrameSize = 1 + (MTU * 2U);

        using PacketView = UanBusPacketView<TIdentifier>;
        using Packet = UanBusPacket<TIdentifier, MaxPayloadSize>;

        TIdentifier node_id;

        explicit UanBusCore(TIdentifier node_id)
            : node_id(node_id),
              buffered_frame_size_(0),
              has_buffered_packet_(false),
              receiving_frame_(false),
              escaping_(false),
              frame_length_(0),
              last_byte_us_(0)
        {
        }

        void poll(uint32_t now_us, uint32_t receive_timeout_us)
        {
            if (receiving_frame_ && elapsedMicros(last_byte_us_, now_us) > receive_timeout_us)
            {
                resetReceiveState();
            }
        }

        bool ingestByte(uint8_t byte, uint32_t timestamp_us)
        {
            if (byte == FrameDelimiter)
            {
                resetReceiveState();
                startFrame(timestamp_us);
                return true;
            }

            if (!receiving_frame_)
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

            last_byte_us_ = timestamp_us;

            if (buffered_frame_size_ >= MTU)
            {
                resetReceiveState();
                return true;
            }

            buffered_frame_bytes_[buffered_frame_size_++] = byte;

            if (frame_length_ == 0 && buffered_frame_size_ >= HeaderSize)
            {
                const size_t payload_offset = payloadStartOffset();
                const uint16_t payload_length =
                    readLittleEndian<uint16_t>(&buffered_frame_bytes_[payload_offset - sizeof(uint16_t)]);

                if (payload_length > MaxPayloadSize)
                {
                    resetReceiveState();
                    return true;
                }

                frame_length_ = HeaderSize + payload_length + sizeof(TCrc);
                if (frame_length_ > MTU)
                {
                    resetReceiveState();
                    return true;
                }
            }

            if (frame_length_ != 0 && buffered_frame_size_ == frame_length_)
            {
                receiving_frame_ = false;
                escaping_ = false;
                frame_length_ = 0;
                has_buffered_packet_ = acceptFrame(buffered_frame_bytes_, buffered_frame_size_);
                if (!has_buffered_packet_)
                {
                    buffered_frame_size_ = 0;
                }
            }

            return true;
        }

        bool peekReceivedPacket(Packet &packet) const
        {
            if (!has_buffered_packet_)
            {
                return false;
            }

            const uint8_t *frame_bytes = buffered_frame_bytes_;
            const size_t source_offset = 2;
            const size_t destination_offset = source_offset + IdentifierBytes;
            const size_t length_offset = destination_offset + IdentifierBytes;
            const size_t payload_offset = length_offset + sizeof(uint16_t);

            packet.source = readLittleEndian<TIdentifier>(&frame_bytes[source_offset]);
            packet.destination = readLittleEndian<TIdentifier>(&frame_bytes[destination_offset]);
            packet.sequence = frame_bytes[1];
            packet.length = readLittleEndian<uint16_t>(&frame_bytes[length_offset]);
            if (packet.length != 0)
            {
                memcpy(packet.payload, &frame_bytes[payload_offset], packet.length);
            }
            return true;
        }

        bool popReceivedPacket(Packet &packet)
        {
            if (!has_buffered_packet_)
            {
                return false;
            }

            const bool has_packet = peekReceivedPacket(packet);
            clearBufferedPacket();
            return has_packet;
        }

        bool makeOutboundPacket(TIdentifier destination,
                                const uint8_t *payload,
                                size_t payload_length,
                                uint8_t sequence,
                                Packet &packet) const
        {
            if (payload == NULL || payload_length > MaxPayloadSize)
            {
                return false;
            }

            packet.source = node_id;
            packet.destination = destination;
            packet.sequence = sequence;
            packet.length = payload_length;
            if (payload_length != 0)
            {
                memcpy(packet.payload, payload, payload_length);
            }

            return true;
        }

        bool copyOutboundPacket(const Packet &input, Packet &packet) const
        {
            if (input.length > MaxPayloadSize)
            {
                return false;
            }

            packet.source = node_id;
            packet.destination = input.destination;
            packet.sequence = input.sequence;
            packet.length = input.length;
            if (packet.length != 0)
            {
                memcpy(packet.payload, input.payload, packet.length);
            }

            return true;
        }

        bool copyOutboundPacket(const PacketView &input, Packet &packet) const
        {
            if (input.length > MaxPayloadSize)
            {
                return false;
            }

            if (input.length != 0 && input.payload == NULL)
            {
                return false;
            }

            packet.source = node_id;
            packet.destination = input.destination;
            packet.sequence = input.sequence;
            packet.length = input.length;
            if (packet.length != 0)
            {
                memcpy(packet.payload, input.payload, packet.length);
            }

            return true;
        }

        bool encodePacket(const Packet &packet,
                          uint8_t *encoded_frame,
                          size_t &encoded_size) const
        {
            if (packet.length > MaxPayloadSize)
            {
                return false;
            }

            encoded_size = 0;
            if (!appendFrameByte(encoded_frame, encoded_size, FrameDelimiter))
            {
                return false;
            }

            uint64_t crc = initialCrcValue();
            if (!appendChecksummedFrameByte(encoded_frame, encoded_size, crc, ProtocolVersion) ||
                !appendChecksummedFrameByte(encoded_frame, encoded_size, crc, packet.sequence) ||
                !appendLittleEndianFrameValue(encoded_frame, encoded_size, crc, packet.source) ||
                !appendLittleEndianFrameValue(encoded_frame, encoded_size, crc, packet.destination) ||
                !appendLittleEndianFrameValue(encoded_frame, encoded_size, crc, static_cast<uint16_t>(packet.length)))
            {
                return false;
            }

            for (size_t index = 0; index < packet.length; ++index)
            {
                if (!appendChecksummedFrameByte(encoded_frame, encoded_size, crc, packet.payload[index]))
                {
                    return false;
                }
            }

            const TCrc frame_crc = finalizeCrcValue(crc);
            if (!appendLittleEndianFrameValue(encoded_frame, encoded_size, frame_crc))
            {
                return false;
            }

            return true;
        }

    private:
        static constexpr uint8_t FrameDelimiter = 0x7E;
        static constexpr uint8_t EscapeByte = 0x7D;
        static constexpr uint8_t EscapeXor = 0x20;
        static constexpr uint8_t ProtocolVersion = 1;
        static constexpr size_t HeaderSize =
            1 + 1 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t);
        static constexpr size_t MinimumFrameSize = HeaderSize + sizeof(TCrc);

        static uint32_t elapsedMicros(uint32_t start_us, uint32_t now_us)
        {
            return static_cast<uint32_t>(now_us - start_us);
        }

        void startFrame(uint32_t timestamp_us)
        {
            if (has_buffered_packet_)
            {
                return;
            }

            buffered_frame_size_ = 0;
            receiving_frame_ = true;
            escaping_ = false;
            frame_length_ = 0;
            last_byte_us_ = timestamp_us;
        }

        bool acceptFrame(const uint8_t *frame_bytes, size_t frame_size) const
        {
            if (frame_size < MinimumFrameSize)
            {
                return false;
            }

            if (frame_bytes[0] != ProtocolVersion)
            {
                return false;
            }

            const size_t crc_offset = frame_size - sizeof(TCrc);
            const TCrc expected_crc = readLittleEndian<TCrc>(&frame_bytes[crc_offset]);
            const TCrc computed_crc = computeCrc(frame_bytes, crc_offset);
            if (computed_crc != expected_crc)
            {
                return false;
            }

            const size_t source_offset = 2;
            const size_t destination_offset = source_offset + IdentifierBytes;
            const size_t length_offset = destination_offset + IdentifierBytes;
            const uint16_t payload_length =
                readLittleEndian<uint16_t>(&frame_bytes[length_offset]);
            const TIdentifier source = readLittleEndian<TIdentifier>(&frame_bytes[source_offset]);
            const TIdentifier destination =
                readLittleEndian<TIdentifier>(&frame_bytes[destination_offset]);

            if (source == node_id)
            {
                return false;
            }

            if (destination != node_id && destination != BroadcastId)
            {
                return false;
            }

            return payload_length <= MaxPayloadSize;
        }

        void resetReceiveState()
        {
            receiving_frame_ = false;
            escaping_ = false;
            frame_length_ = 0;
            if (!has_buffered_packet_)
            {
                buffered_frame_size_ = 0;
            }
        }

        void clearBufferedPacket()
        {
            has_buffered_packet_ = false;
            buffered_frame_size_ = 0;
        }

        static constexpr size_t payloadStartOffset()
        {
            return 2 + IdentifierBytes + IdentifierBytes + sizeof(uint16_t);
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

        static bool appendFrameByte(uint8_t *encoded_frame, size_t &encoded_size, uint8_t byte)
        {
            if (encoded_size >= MaxEncodedFrameSize)
            {
                return false;
            }

            encoded_frame[encoded_size++] = byte;
            return true;
        }

        static bool appendEscapedFrameByte(uint8_t *encoded_frame, size_t &encoded_size, uint8_t byte)
        {
            if (byte == FrameDelimiter || byte == EscapeByte)
            {
                return appendFrameByte(encoded_frame, encoded_size, EscapeByte) &&
                       appendFrameByte(encoded_frame, encoded_size, static_cast<uint8_t>(byte ^ EscapeXor));
            }

            return appendFrameByte(encoded_frame, encoded_size, byte);
        }

        static bool appendChecksummedFrameByte(uint8_t *encoded_frame,
                                               size_t &encoded_size,
                                               uint64_t &crc,
                                               uint8_t byte)
        {
            crc = updateCrcByte(crc, byte);
            return appendEscapedFrameByte(encoded_frame, encoded_size, byte);
        }

        template <typename TValue>
        static bool appendLittleEndianFrameValue(uint8_t *encoded_frame,
                                                 size_t &encoded_size,
                                                 TValue value)
        {
            using UnsignedValue = typename std::make_unsigned<TValue>::type;
            UnsignedValue raw_value = static_cast<UnsignedValue>(value);
            for (size_t index = 0; index < sizeof(TValue); ++index)
            {
                if (!appendEscapedFrameByte(encoded_frame,
                                            encoded_size,
                                            static_cast<uint8_t>(raw_value & 0xFFU)))
                {
                    return false;
                }
                raw_value = static_cast<UnsignedValue>(raw_value >> 8U);
            }

            return true;
        }

        template <typename TValue>
        static bool appendLittleEndianFrameValue(uint8_t *encoded_frame,
                                                 size_t &encoded_size,
                                                 uint64_t &crc,
                                                 TValue value)
        {
            using UnsignedValue = typename std::make_unsigned<TValue>::type;
            UnsignedValue raw_value = static_cast<UnsignedValue>(value);
            for (size_t index = 0; index < sizeof(TValue); ++index)
            {
                const uint8_t byte = static_cast<uint8_t>(raw_value & 0xFFU);
                if (!appendChecksummedFrameByte(encoded_frame, encoded_size, crc, byte))
                {
                    return false;
                }
                raw_value = static_cast<UnsignedValue>(raw_value >> 8U);
            }

            return true;
        }

        size_t buffered_frame_size_;
        uint8_t buffered_frame_bytes_[MTU];
        bool has_buffered_packet_;
        bool receiving_frame_;
        bool escaping_;
        size_t frame_length_;
        uint32_t last_byte_us_;
    };
} // namespace uanbus_detail