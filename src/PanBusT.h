#pragma once

#include <limits>
#include <stdint.h>
#include <string.h>
#include <type_traits>
#include <utility>

namespace panbus_detail
{
    template <typename T, typename = void>
    struct HasSerialWrite : std::false_type
    {
    };

    template <typename T>
    struct HasSerialWrite<T,
                          std::void_t<decltype(std::declval<T &>().write(
                              static_cast<const uint8_t *>(nullptr),
                              size_t{}))>> : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasSerialReadBytes : std::false_type
    {
    };

    template <typename T>
    struct HasSerialReadBytes<T,
                              std::void_t<decltype(std::declval<T &>().readBytes(
                                  static_cast<uint8_t *>(nullptr),
                                  size_t{}))>> : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasSerialAvailable : std::false_type
    {
    };

    template <typename T>
    struct HasSerialAvailable<T,
                              std::void_t<decltype(std::declval<T &>().available())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasDigitalRead : std::false_type
    {
    };

    template <typename T>
    struct HasDigitalRead<T,
                          std::void_t<decltype(std::declval<T &>().digitalRead(int{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasDigitalWritePinValue : std::false_type
    {
    };

    template <typename T>
    struct HasDigitalWritePinValue<
        T,
        std::void_t<decltype(std::declval<T &>().digitalWrite(int{}, int{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasDigitalWriteValue : std::false_type
    {
    };

    template <typename T>
    struct HasDigitalWriteValue<T,
                                std::void_t<decltype(std::declval<T &>().digitalWrite(int{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasHigh : std::false_type
    {
    };

    template <typename T>
    struct HasHigh<T, std::void_t<decltype(std::declval<const T &>().high())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasLow : std::false_type
    {
    };

    template <typename T>
    struct HasLow<T, std::void_t<decltype(std::declval<const T &>().low())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasMicros : std::false_type
    {
    };

    template <typename T>
    struct HasMicros<T, std::void_t<decltype(std::declval<const T &>().micros())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasDelayMicroseconds : std::false_type
    {
    };

    template <typename T>
    struct HasDelayMicroseconds<
        T,
        std::void_t<decltype(std::declval<const T &>().delayMicroseconds(uint32_t{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasRandomSeed : std::false_type
    {
    };

    template <typename T>
    struct HasRandomSeed<T,
                         std::void_t<decltype(std::declval<const T &>().randomSeed(
                             static_cast<unsigned long>(0)))>> : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasRandom : std::false_type
    {
    };

    template <typename T>
    struct HasRandom<T,
                     std::void_t<decltype(std::declval<const T &>().random(long{}))>>
        : std::true_type
    {
    };

    template <typename TSerial,
              typename TGPIO,
              typename TIdentifier,
              size_t MTU,
              uint32_t SerialBaudRate,
              typename TCrc>
    struct IsValidPanBusConfig
        : std::integral_constant<
              bool,
              (MTU - (1U + 1U + sizeof(TIdentifier) + sizeof(TIdentifier) +
                      sizeof(uint16_t) + sizeof(TCrc)) <=
               static_cast<size_t>(std::numeric_limits<int>::max())) &&
                  HasSerialWrite<TSerial>::value &&
                  HasSerialReadBytes<TSerial>::value &&
                  HasSerialAvailable<TSerial>::value &&
                  !std::is_same<TGPIO, void>::value &&
                  std::is_copy_constructible<TGPIO>::value &&
                  std::is_copy_assignable<TGPIO>::value &&
                  std::is_default_constructible<TGPIO>::value &&
                  HasDigitalRead<TGPIO>::value &&
                  (HasDigitalWritePinValue<TGPIO>::value ||
                   HasDigitalWriteValue<TGPIO>::value) &&
                  HasHigh<TGPIO>::value &&
                  HasLow<TGPIO>::value &&
                  HasMicros<TGPIO>::value &&
                  HasDelayMicroseconds<TGPIO>::value &&
                  HasRandomSeed<TGPIO>::value &&
                  HasRandom<TGPIO>::value &&
                  std::is_integral<TIdentifier>::value &&
                  std::is_unsigned<TIdentifier>::value &&
                  std::is_integral<TCrc>::value &&
                  std::is_unsigned<TCrc>::value &&
                  (sizeof(TCrc) <= 4U) &&
                  (SerialBaudRate > 0U) &&
                  (MTU > (1U + 1U + sizeof(TIdentifier) + sizeof(TIdentifier) +
                          sizeof(uint16_t) + sizeof(TCrc)))>
    {
    };
} // namespace panbus_detail

template <uint32_t SerialBaudRate,
          typename TSerial,
          typename TGPIO,
          typename TIdentifier,
          size_t MTU,
          typename TCrc,
          typename std::enable_if<panbus_detail::IsValidPanBusConfig<TSerial,
                                                                     TGPIO,
                                                                     TIdentifier,
                                                                     MTU,
                                                                     SerialBaudRate,
                                                                     TCrc>::value,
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
          packet_ready_(false),
          pending_packet_ready_(false),
          receiving_(false),
          escaping_(false),
          allow_secondary_packet_(false),
          raw_length_(0),
          expected_length_(0),
          last_rx_byte_us_(0),
          last_bus_activity_us_(gpio_.micros())
    {
        setDriverEnabled(false);
        gpio_.randomSeed(static_cast<unsigned long>(last_bus_activity_us_) ^
                         static_cast<unsigned long>(node_id_));
    }

    void setNodeId(TIdentifier node_id) { node_id_ = node_id; }

    TIdentifier nodeId() const { return node_id_; }

    void poll()
    {
        if (receiving_ && elapsedMicros(last_rx_byte_us_) > ReceiveTimeoutUs)
        {
            resetReceiver();
        }
        pumpReceive();
    }

    int available()
    {
        poll();
        if (!packet_ready_)
        {
            return 0;
        }

        if (rx_packet_.length > MaxPayloadSize)
        {
            return -1;
        }

        return static_cast<int>(rx_packet_.length);
    }

    bool receive(ReadResult &result, uint8_t *payload_buffer, size_t payload_capacity)
    {
        poll();
        if (!packet_ready_)
        {
            return false;
        }

        result.source = rx_packet_.source;
        result.destination = rx_packet_.destination;
        result.flags = rx_packet_.flags;
        result.length = rx_packet_.length;
        result.bytes_read = rx_packet_.length < payload_capacity ? rx_packet_.length : payload_capacity;
        result.truncated = result.bytes_read != rx_packet_.length;

        if (payload_buffer != NULL && result.bytes_read != 0)
        {
            memcpy(payload_buffer, rx_packet_.payload, result.bytes_read);
        }

        packet_ready_ = false;
        if (pending_packet_ready_)
        {
            rx_packet_ = pending_packet_;
            pending_packet_ready_ = false;
            packet_ready_ = true;
        }

        return true;
    }

    template <size_t PayloadCapacity>
    bool receive(ReadResult &result, uint8_t (&payload_buffer)[PayloadCapacity])
    {
        return receive(result, payload_buffer, PayloadCapacity);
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

            return writeFrame(destination, payload, payload_length, flags);
        }

        return false;
    }

private:
    bool isDriverEnabled() { return readPin(driver_enable_pin_) == gpio_.high(); }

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

    uint32_t elapsedMicros(uint32_t start_us) const
    {
        return static_cast<uint32_t>(gpio_.micros() - start_us);
    }

    static constexpr uint32_t ceilDivide(uint32_t numerator, uint32_t denominator)
    {
        return (numerator + denominator - 1U) / denominator;
    }

    size_t pumpReceive()
    {
        size_t bytes_read = 0;
        allow_secondary_packet_ = !packet_ready_;

        while (serial_.available() > 0)
        {
            uint8_t byte = 0;
            if (serial_.readBytes(&byte, 1) != 1)
            {
                break;
            }

            ++bytes_read;
            last_bus_activity_us_ = gpio_.micros();
            handleReceivedByte(byte);
        }

        allow_secondary_packet_ = false;

        return bytes_read;
    }

    void handleReceivedByte(uint8_t byte)
    {
        if (byte == FrameDelimiter)
        {
            receiving_ = true;
            escaping_ = false;
            raw_length_ = 0;
            expected_length_ = 0;
            last_rx_byte_us_ = gpio_.micros();
            return;
        }

        if (!receiving_)
        {
            return;
        }

        if (escaping_)
        {
            byte ^= EscapeXor;
            escaping_ = false;
        }
        else if (byte == EscapeByte)
        {
            escaping_ = true;
            return;
        }

        last_rx_byte_us_ = gpio_.micros();

        if (raw_length_ >= MTU)
        {
            resetReceiver();
            return;
        }

        rx_raw_buffer_[raw_length_++] = byte;

        if (expected_length_ == 0 && raw_length_ >= HeaderSize)
        {
            const size_t payload_offset = payloadOffset();
            const uint16_t payload_length =
                readLittleEndian<uint16_t>(&rx_raw_buffer_[payload_offset - sizeof(uint16_t)]);

            if (payload_length > MaxPayloadSize)
            {
                resetReceiver();
                return;
            }

            expected_length_ = HeaderSize + payload_length + sizeof(TCrc);
            if (expected_length_ > MTU)
            {
                resetReceiver();
                return;
            }
        }

        if (expected_length_ != 0 && raw_length_ == expected_length_)
        {
            commitReceivedFrame();
            resetReceiver();
        }
    }

    void commitReceivedFrame()
    {
        if (raw_length_ < FrameOverhead)
        {
            return;
        }

        if (rx_raw_buffer_[0] != ProtocolVersion)
        {
            return;
        }

        const size_t crc_offset = raw_length_ - sizeof(TCrc);
        const TCrc expected_crc = readLittleEndian<TCrc>(&rx_raw_buffer_[crc_offset]);
        const TCrc computed_crc = computeCrc(rx_raw_buffer_, crc_offset);
        if (computed_crc != expected_crc)
        {
            return;
        }

        const size_t source_offset = 2;
        const size_t destination_offset = source_offset + IdentifierBytes;
        const size_t length_offset = destination_offset + IdentifierBytes;
        const size_t payload_offset = length_offset + sizeof(uint16_t);
        const uint16_t payload_length =
            readLittleEndian<uint16_t>(&rx_raw_buffer_[length_offset]);
        const TIdentifier source = readLittleEndian<TIdentifier>(&rx_raw_buffer_[source_offset]);
        const TIdentifier destination =
            readLittleEndian<TIdentifier>(&rx_raw_buffer_[destination_offset]);

        if (source == node_id_)
        {
            return;
        }

        if (destination != node_id_ && destination != BroadcastId)
        {
            return;
        }

        Packet *target_packet = &rx_packet_;
        bool *target_ready = &packet_ready_;

        if (packet_ready_)
        {
            if (!allow_secondary_packet_ || pending_packet_ready_)
            {
                return;
            }

            target_packet = &pending_packet_;
            target_ready = &pending_packet_ready_;
        }

        target_packet->source = source;
        target_packet->destination = destination;
        target_packet->flags = rx_raw_buffer_[1];
        target_packet->length = payload_length;
        if (payload_length != 0)
        {
            memcpy(target_packet->payload, &rx_raw_buffer_[payload_offset], payload_length);
        }
        *target_ready = true;
    }

    bool waitForIdleWindow(uint32_t timeout_us)
    {
        const uint32_t start_us = gpio_.micros();
        uint32_t idle_since_us = gpio_.micros();

        while (elapsedMicros(start_us) < timeout_us)
        {
            const size_t bytes_seen = pumpReceive();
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

    bool waitBackoff(uint16_t backoff_slots)
    {
        const uint32_t backoff_start_us = gpio_.micros();
        const uint32_t total_backoff_us =
            static_cast<uint32_t>(backoff_slots) * SlotTimeUs;

        while (elapsedMicros(backoff_start_us) < total_backoff_us)
        {
            if (pumpReceive() != 0 || serial_.available() > 0)
            {
                return false;
            }
        }

        return true;
    }

    bool writeFrame(TIdentifier destination,
                    const uint8_t *payload,
                    size_t payload_length,
                    uint8_t flags)
    {
        const size_t raw_length =
            buildRawFrame(destination, payload, payload_length, flags, tx_raw_buffer_);
        if (raw_length == 0)
        {
            return false;
        }

        const size_t encoded_length = encodeFrame(tx_raw_buffer_, raw_length, tx_wire_buffer_);

        setDriverEnabled(true);
        gpio_.delayMicroseconds(TurnaroundTimeUs);
        const size_t bytes_written = serial_.write(tx_wire_buffer_, encoded_length);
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

    void resetReceiver()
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
    int driver_enable_pin_;
    TIdentifier node_id_;
    Packet rx_packet_;
    bool packet_ready_;
    Packet pending_packet_;
    bool pending_packet_ready_;
    bool receiving_;
    bool escaping_;
    bool allow_secondary_packet_;
    size_t raw_length_;
    size_t expected_length_;
    uint32_t last_rx_byte_us_;
    uint32_t last_bus_activity_us_;
    uint8_t rx_raw_buffer_[MTU];
    uint8_t tx_raw_buffer_[MTU];
    uint8_t tx_wire_buffer_[1 + (MTU * 2U)];
};
