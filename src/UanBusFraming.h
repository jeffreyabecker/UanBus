#pragma once

#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <type_traits>

namespace uanbus_detail
{
    struct UanBusFrameView
    {
        uint16_t control;
        uint8_t source;
        uint8_t destination;
        size_t length;
        const uint8_t *payload;
    };

    template <size_t TPayloadCapacity>
    struct UanBusFrame
    {
        static constexpr size_t PayloadCapacity = TPayloadCapacity;

        uint16_t control;
        uint8_t source;
        uint8_t destination;
        size_t length;
        uint8_t payload[TPayloadCapacity];
    };

    template <size_t MTU>
    class UanBusFraming
    {
    public:
        static constexpr size_t IdentifierBytes = sizeof(uint8_t);
        static constexpr size_t ControlBytes = sizeof(uint16_t);
        static constexpr uint8_t ProtocolVersion = 1;
        static constexpr uint8_t VersionBits = 4;
        static constexpr uint8_t ControlDataBits = 16 - VersionBits;
        static constexpr uint16_t ControlDataMask = static_cast<uint16_t>((1U << ControlDataBits) - 1U);
        static constexpr uint8_t VersionShift = ControlDataBits;
        static constexpr size_t MaxPayloadSize =
            MTU - (ControlBytes + IdentifierBytes + IdentifierBytes + sizeof(uint16_t) + sizeof(uint16_t));
        static constexpr uint8_t BroadcastId = std::numeric_limits<uint8_t>::max();
        static constexpr size_t MaxEncodedFrameSize = 1 + (MTU * 2U);
        static constexpr uint16_t DefaultControl = static_cast<uint16_t>(ProtocolVersion) << VersionShift;

        using FrameView = UanBusFrameView;
        using Frame = UanBusFrame<MaxPayloadSize>;

        uint8_t node_id;

        explicit UanBusFraming(uint8_t node_id)
            : node_id(node_id),
              buffered_frame_size_(0),
              has_buffered_frame_(false),
              receiving_frame_(false),
              escaping_(false),
              frame_length_(0),
              last_byte_us_(0)
        {
        }

        static constexpr uint16_t makeControl(uint16_t control_data = 0)
        {
            return static_cast<uint16_t>(DefaultControl | (control_data & ControlDataMask));
        }

        static constexpr uint16_t controlData(uint16_t control)
        {
            return static_cast<uint16_t>(control & ControlDataMask);
        }

        static constexpr uint8_t versionFromControl(uint16_t control)
        {
            return static_cast<uint8_t>(control >> VersionShift);
        }

        static constexpr uint8_t protocolVersion(uint16_t control)
        {
            return versionFromControl(control);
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

                frame_length_ = HeaderSize + payload_length + sizeof(uint16_t);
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
                has_buffered_frame_ = acceptFrame(buffered_frame_bytes_, buffered_frame_size_);
                if (!has_buffered_frame_)
                {
                    buffered_frame_size_ = 0;
                }
            }

            return true;
        }

        bool peekReceivedFrame(Frame &frame) const
        {
            if (!has_buffered_frame_)
            {
                return false;
            }

            const uint8_t *frame_bytes = buffered_frame_bytes_;
            const size_t source_offset = ControlBytes;
            const size_t destination_offset = source_offset + IdentifierBytes;
            const size_t length_offset = destination_offset + IdentifierBytes;
            const size_t payload_offset = length_offset + sizeof(uint16_t);

            frame.control = readLittleEndian<uint16_t>(frame_bytes);
            frame.source = frame_bytes[source_offset];
            frame.destination = frame_bytes[destination_offset];
            frame.length = readLittleEndian<uint16_t>(&frame_bytes[length_offset]);
            if (frame.length != 0)
            {
                memcpy(frame.payload, &frame_bytes[payload_offset], frame.length);
            }
            return true;
        }

        bool popReceivedFrame(Frame &frame)
        {
            if (!has_buffered_frame_)
            {
                return false;
            }

            const bool has_frame = peekReceivedFrame(frame);
            clearBufferedFrame();
            return has_frame;
        }

        bool makeOutboundFrame(uint8_t destination,
                               const uint8_t *payload,
                               size_t payload_length,
                               uint16_t control,
                               Frame &frame) const
        {
            if (payload == NULL || payload_length > MaxPayloadSize)
            {
                return false;
            }

            frame.control = makeControl(control);
            frame.source = node_id;
            frame.destination = destination;
            frame.length = payload_length;
            if (payload_length != 0)
            {
                memcpy(frame.payload, payload, payload_length);
            }

            return true;
        }

        bool copyOutboundFrame(const Frame &input, Frame &frame) const
        {
            if (input.length > MaxPayloadSize)
            {
                return false;
            }

            frame.control = makeControl(input.control);
            frame.source = node_id;
            frame.destination = input.destination;
            frame.length = input.length;
            if (frame.length != 0)
            {
                memcpy(frame.payload, input.payload, frame.length);
            }

            return true;
        }

        bool copyOutboundFrame(const FrameView &input, Frame &frame) const
        {
            if (input.length > MaxPayloadSize)
            {
                return false;
            }

            if (input.length != 0 && input.payload == NULL)
            {
                return false;
            }

            frame.control = makeControl(input.control);
            frame.source = node_id;
            frame.destination = input.destination;
            frame.length = input.length;
            if (frame.length != 0)
            {
                memcpy(frame.payload, input.payload, frame.length);
            }

            return true;
        }

        bool encodeFrame(const Frame &frame,
                         uint8_t *encoded_frame,
                         size_t &encoded_size) const
        {
            if (frame.length > MaxPayloadSize)
            {
                return false;
            }

            const uint16_t control = makeControl(frame.control);

            encoded_size = 0;
            if (!appendFrameByte(encoded_frame, encoded_size, FrameDelimiter))
            {
                return false;
            }

            uint64_t crc = initialCrcValue();
            if (!appendLittleEndianFrameValue(encoded_frame, encoded_size, crc, control) ||
                !appendLittleEndianFrameValue(encoded_frame, encoded_size, crc, frame.source) ||
                !appendLittleEndianFrameValue(encoded_frame, encoded_size, crc, frame.destination) ||
                !appendLittleEndianFrameValue(encoded_frame, encoded_size, crc, static_cast<uint16_t>(frame.length)))
            {
                return false;
            }

            for (size_t index = 0; index < frame.length; ++index)
            {
                if (!appendChecksummedFrameByte(encoded_frame, encoded_size, crc, frame.payload[index]))
                {
                    return false;
                }
            }

            const uint16_t frame_crc = finalizeCrcValue(crc);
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
        static constexpr size_t HeaderSize =
            ControlBytes + IdentifierBytes + IdentifierBytes + sizeof(uint16_t);
        static constexpr size_t MinimumFrameSize = HeaderSize + sizeof(uint16_t);

        static uint32_t elapsedMicros(uint32_t start_us, uint32_t now_us)
        {
            return static_cast<uint32_t>(now_us - start_us);
        }

        void startFrame(uint32_t timestamp_us)
        {
            if (has_buffered_frame_)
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

            const uint16_t control = readLittleEndian<uint16_t>(frame_bytes);
            if (versionFromControl(control) != ProtocolVersion)
            {
                return false;
            }

            const size_t crc_offset = frame_size - sizeof(uint16_t);
            const uint16_t expected_crc = readLittleEndian<uint16_t>(&frame_bytes[crc_offset]);
            const uint16_t computed_crc = computeCrc(frame_bytes, crc_offset);
            if (computed_crc != expected_crc)
            {
                return false;
            }

            const size_t source_offset = ControlBytes;
            const size_t destination_offset = source_offset + IdentifierBytes;
            const size_t length_offset = destination_offset + IdentifierBytes;
            const uint16_t payload_length =
                readLittleEndian<uint16_t>(&frame_bytes[length_offset]);
            const uint8_t source = frame_bytes[source_offset];
            const uint8_t destination = frame_bytes[destination_offset];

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
            if (!has_buffered_frame_)
            {
                buffered_frame_size_ = 0;
            }
        }

        void clearBufferedFrame()
        {
            has_buffered_frame_ = false;
            buffered_frame_size_ = 0;
        }

        static constexpr size_t payloadStartOffset()
        {
            return ControlBytes + IdentifierBytes + IdentifierBytes + sizeof(uint16_t);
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

        static constexpr uint32_t crcPolynomial()
        {
            return 0x1021U;
        }

        static constexpr uint64_t crcMaskValue()
        {
            return 0xFFFFULL;
        }

        static uint64_t initialCrcValue()
        {
            return crcMaskValue();
        }

        static uint64_t updateCrcByte(uint64_t crc, uint8_t byte)
        {
            static constexpr uint32_t width = 16U;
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

        static uint16_t finalizeCrcValue(uint64_t crc)
        {
            return static_cast<uint16_t>(crc & crcMaskValue());
        }

        static uint16_t computeCrc(const uint8_t *data, size_t length)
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
        bool has_buffered_frame_;
        bool receiving_frame_;
        bool escaping_;
        size_t frame_length_;
        uint32_t last_byte_us_;
    };
} // namespace uanbus_detail