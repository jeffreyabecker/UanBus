#pragma once

#include <stdio.h>

#include "ch32m007e8u6_bus.h"
#include "ch32m007e8u6_ws2812.h"

namespace ch32m007e8u6
{
    class DemoApp
    {
    public:
        void setup()
        {
            setupPins();
            serial_bus_.begin();
            strip_.begin();
            strip_.clear();
            setStripState(false);
            network_.setNodeId(deriveNodeId());

            Delay_Ms(50);
            printf("CH32M007 ch32fun example started\n");
            printf("USART2 PA3(TX) / PA2(RX), /RE PC0, DE PC1, LED PD0\n");
            printf("WS2812B control: data PC6, power PD4, buffer 600 pixels\n");
            printf("node id=%u uid=%08lx%08lx%08lx\n",
                   network_.nodeId(),
                   static_cast<unsigned long>(ESIG->UNIID1),
                   static_cast<unsigned long>(ESIG->UNIID2),
                   static_cast<unsigned long>(ESIG->UNIID3));

            network_.onReceive(handleReceivedFrame, this);
            Discovery::sendEnumerationRequest(network_);
        }

        void loop()
        {
            network_.poll();

            const uint32_t now_ms = millisNow();
            if (hasElapsed(now_ms, last_blink_ms_, kBlinkIntervalMs))
            {
                last_blink_ms_ = now_ms;
                led_on_ = !led_on_;
                funDigitalWrite(kLedPin, led_on_ ? FUN_HIGH : FUN_LOW);
            }

            if (hasElapsed(now_ms, last_announcement_ms_, kAnnouncementIntervalMs))
            {
                last_announcement_ms_ = now_ms;
                const bool sent = Discovery::sendAnnouncement(network_);
                printf(sent ? "announcement sent\n" : "announcement deferred\n");
            }

            if (hasElapsed(now_ms, last_enumeration_ms_, kEnumerationIntervalMs))
            {
                last_enumeration_ms_ = now_ms;
                Discovery::sendEnumerationRequest(network_);
            }
        }

    private:
        static constexpr unsigned long kBlinkIntervalMs = 500;
        static constexpr unsigned long kAnnouncementIntervalMs = 2000;
        static constexpr unsigned long kEnumerationIntervalMs = 10000;
        static constexpr uint16_t kMinStripLength = 4;
        static constexpr uint16_t kMaxStripLength = 600;
        static constexpr uint16_t kDefaultStripLength = 8;
        static constexpr uint8_t kBytesPerPixel = 3;

        enum Command : uint8_t
        {
            SetState = 1,
            SetStripLength = 2,
            SetPixels = 3,
            ShowPixels = 4,
        };

        using Strip = Ws2812SpiDma<kMaxStripLength, 16, kWs2812DataPin>;

        static uint16_t readLittleEndianU16(const uint8_t *data)
        {
            return static_cast<uint16_t>(static_cast<uint16_t>(data[0]) |
                                         (static_cast<uint16_t>(data[1]) << 8U));
        }

        static uint32_t hashUniqueIdWord(uint32_t hash, uint32_t value)
        {
            for (uint8_t shift = 0; shift < 32U; shift += 8U)
            {
                hash ^= static_cast<uint8_t>(value >> shift);
                hash *= 16777619UL;
            }

            return hash;
        }

        static uint8_t deriveNodeId()
        {
            uint32_t hash = 2166136261UL;
            hash = hashUniqueIdWord(hash, ESIG->UNIID1);
            hash = hashUniqueIdWord(hash, ESIG->UNIID2);
            hash = hashUniqueIdWord(hash, ESIG->UNIID3);

            return static_cast<uint8_t>((hash % 254U) + 1U);
        }

        void setStripState(bool enabled)
        {
            strip_enabled_ = enabled;
            funDigitalWrite(kStripPowerEnablePin, enabled ? FUN_HIGH : FUN_LOW);
        }

        bool handleCommandFrame(const Ch32Bus::Frame &frame)
        {
            if (frame.length == 0)
            {
                return false;
            }

            switch (frame.payload[0])
            {
            case SetState:
                return handleSetStateCommand(frame);
            case SetStripLength:
                return handleSetStripLengthCommand(frame);
            case SetPixels:
                return handleSetPixelsCommand(frame);
            case ShowPixels:
                return handleShowPixelsCommand(frame);
            default:
                return false;
            }
        }

        bool handleSetStateCommand(const Ch32Bus::Frame &frame)
        {
            if (frame.length != 2)
            {
                printf("set state invalid len=%u\n", frame.length);
                return true;
            }

            setStripState(frame.payload[1] != 0);
            printf("strip state=%u\n", strip_enabled_ ? 1U : 0U);
            return true;
        }

        bool handleSetStripLengthCommand(const Ch32Bus::Frame &frame)
        {
            if (frame.length != 3)
            {
                printf("set length invalid len=%u\n", frame.length);
                return true;
            }

            const uint16_t length = readLittleEndianU16(frame.payload + 1);
            if (length < kMinStripLength || length > kMaxStripLength)
            {
                printf("set length out of range=%u\n", length);
                return true;
            }

            strip_length_ = length;
            printf("strip length=%u\n", strip_length_);
            return true;
        }

        bool handleSetPixelsCommand(const Ch32Bus::Frame &frame)
        {
            if (frame.length < 4)
            {
                printf("set pixels invalid len=%u\n", frame.length);
                return true;
            }

            const uint16_t start_index = readLittleEndianU16(frame.payload + 1);
            const uint8_t pixel_count = frame.payload[3];
            const size_t expected_length = 4U + (static_cast<size_t>(pixel_count) * kBytesPerPixel);
            if (frame.length != expected_length)
            {
                printf("set pixels length mismatch got=%u want=%u\n",
                       frame.length,
                       static_cast<unsigned>(expected_length));
                return true;
            }

            const size_t end_index = static_cast<size_t>(start_index) + pixel_count;
            if (start_index >= kMaxStripLength || end_index > kMaxStripLength)
            {
                printf("set pixels out of range start=%u count=%u\n", start_index, pixel_count);
                return true;
            }

            for (uint8_t pixel_index = 0; pixel_index < pixel_count; ++pixel_index)
            {
                const size_t offset = 4U + (static_cast<size_t>(pixel_index) * kBytesPerPixel);
                strip_.setRgb(static_cast<size_t>(start_index) + pixel_index,
                              frame.payload[offset],
                              frame.payload[offset + 1U],
                              frame.payload[offset + 2U]);
            }

            printf("set pixels start=%u count=%u\n", start_index, pixel_count);
            return true;
        }

        bool handleShowPixelsCommand(const Ch32Bus::Frame &frame)
        {
            if (frame.length != 1)
            {
                printf("show pixels invalid len=%u\n", frame.length);
                return true;
            }

            const bool started = strip_.show(strip_length_);
            printf(started ? "show pixels len=%u\n" : "show pixels busy\n", strip_length_);
            return true;
        }

        static void handleReceivedFrame(void *context, const Ch32Bus::Frame &frame)
        {
            DemoApp *app = static_cast<DemoApp *>(context);
            if (app != NULL)
            {
                app->onReceivedFrame(frame);
            }
        }

        void onReceivedFrame(const Ch32Bus::Frame &frame)
        {
            const uint8_t message_type = Discovery::decode(frame);
            if (message_type != 0)
            {
                if (message_type == uan::EnumerationRequest && frame.destination == Ch32Bus::BroadcastId)
                {
                    Discovery::sendEnumerationResponse(network_, frame.source);
                }

                printf("discovery from %u type=%u\n", frame.source, message_type);
                return;
            }

            if (handleCommandFrame(frame))
            {
                return;
            }

            printf("unknown payload from %u len=%u\n", frame.source, frame.length);
        }

        Ch32Usart2 serial_bus_;
        Ch32Bus network_{1,
                         serial_bus_,
                         kRs485ReceiverEnablePin,
                         kRs485DriverEnablePin};
        Strip strip_;
        bool led_on_ = false;
        bool strip_enabled_ = false;
        uint16_t strip_length_ = kDefaultStripLength;
        uint32_t last_blink_ms_ = 0;
        uint32_t last_announcement_ms_ = 0;
        uint32_t last_enumeration_ms_ = 0;
    };
} // namespace ch32m007e8u6