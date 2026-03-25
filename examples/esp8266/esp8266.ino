#include <Arduino.h>

#include "UanBus.h"

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

constexpr unsigned long kBlinkIntervalMs = 500;
constexpr unsigned long kAnnouncementIntervalMs = 2000;
constexpr int kLedPin = LED_BUILTIN;
constexpr int kRs485ReceiverEnablePin = 5;
constexpr int kRs485DriverEnablePin = 4;
constexpr uint8_t kNodeId = 1;

using Discovery = uan::Discovery<UanBus>;
HardwareSerial &DebugSerial = Serial1;

UanBus Network(kNodeId,
               Serial,
               kRs485ReceiverEnablePin,
               kRs485DriverEnablePin);

void handleReceivedFrame(void *, const UanBus::Frame &frame)
{
  const uint8_t message_type = Discovery::decode(frame);
  if (message_type != 0)
  {
    if (message_type == uan::EnumerationRequest &&
        frame.destination == UanBus::BroadcastId)
    {
      Discovery::sendEnumerationResponse(Network, frame.source);
    }

    DebugSerial.print("Discovery update from ");
    DebugSerial.println(frame.source);
    return;
  }

  DebugSerial.print("RX from ");
  DebugSerial.print(frame.source);
  DebugSerial.print(" len=");
  DebugSerial.print(frame.length);
  DebugSerial.print(" data=");
  DebugSerial.write(frame.payload, frame.length);
  DebugSerial.println();
}

void setup()
{
  pinMode(kLedPin, OUTPUT);
  pinMode(kRs485ReceiverEnablePin, OUTPUT);
  pinMode(kRs485DriverEnablePin, OUTPUT);
  digitalWrite(kRs485ReceiverEnablePin, LOW);
  digitalWrite(kRs485DriverEnablePin, LOW);
  DebugSerial.begin(115200);
  Serial.begin(UanBus::BaudRate);
  delay(200);
  DebugSerial.println("ESP8266 Arduino example started");
  DebugSerial.println("RS485 peer network ready");
  Network.onReceive(handleReceivedFrame, NULL);
}

void loop()
{
  static bool led_on = false;
  static unsigned long last_toggle_ms = 0;
  static unsigned long last_announcement_ms = 0;

  Discovery::sendEnumerationRequest(Network);
  for (;;)
  {
    const unsigned long now_ms = millis();
    if (now_ms - last_toggle_ms < kBlinkIntervalMs)
    {
      Network.poll();
    }
    else
    {
      last_toggle_ms = now_ms;
      led_on = !led_on;
      digitalWrite(kLedPin, led_on ? HIGH : LOW);
    }

    if (now_ms - last_announcement_ms >= kAnnouncementIntervalMs)
    {
      last_announcement_ms = now_ms;
      const bool sent = Discovery::sendAnnouncement(Network);
      DebugSerial.println(sent ? "RS485 broadcast sent" : "RS485 broadcast deferred");
    }
  }
}