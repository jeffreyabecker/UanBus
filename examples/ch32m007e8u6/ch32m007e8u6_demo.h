#pragma once

#include <stdio.h>

#include "ch32m007e8u6_bus.h"

namespace ch32m007e8u6
{
    class DemoApp
    {
    public:
        void setup()
        {
            setupPins();
            serial_bus_.begin();

            Delay_Ms(50);
            printf("CH32M007 ch32fun example started\n");
            printf("USART2 PA3(TX) / PA2(RX), /RE PC0, DE PC1, LED PD0\n");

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
        static constexpr uint8_t kNodeId = 1;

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

            printf("rx from %u len=%u\n", frame.source, frame.length);
        }

        Ch32Usart2 serial_bus_;
        Ch32Bus network_{kNodeId,
                         serial_bus_,
                         kRs485ReceiverEnablePin,
                         kRs485DriverEnablePin};
        bool led_on_ = false;
        uint32_t last_blink_ms_ = 0;
        uint32_t last_announcement_ms_ = 0;
        uint32_t last_enumeration_ms_ = 0;
    };
} // namespace ch32m007e8u6