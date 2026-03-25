#include <Arduino.h>

#include "UanBus.h"
#include "UanBusDiscovery.h"

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

namespace
{
  constexpr unsigned long kBlinkIntervalMs = 500;
  constexpr unsigned long kAnnouncementIntervalMs = 2000;
  constexpr int kLedPin = LED_BUILTIN;
  constexpr int kRs485RxPin = 16;
  constexpr int kRs485TxPin = 17;
  constexpr int kRs485ReceiverEnablePin = 5;
  constexpr int kRs485DriverEnablePin = 4;
  constexpr uint8_t kNodeId = 1;

  HardwareSerial BusSerial(2);
  UanBus Network(kNodeId,
                 BusSerial,
                 kRs485ReceiverEnablePin,
                 kRs485DriverEnablePin);
  uanbus_discovery::Discovery<UanBus> Discovery;

  void handleReceivedFrame(void *, const UanBus::Frame &frame)
  {
    const uint8_t message_type = uanbus_discovery::Discovery<UanBus>::decode(frame);
    if (message_type != 0)
    {
      if (message_type == uanbus_discovery::EnumerationRequest &&
          frame.destination == UanBus::BroadcastId)
      {
        Discovery.sendEnumerationResponse(Network, frame.source);
      }

      Serial.print("Discovery update from ");
      Serial.println(frame.source);
      return;
    }

    Serial.print("RX from ");
    Serial.print(frame.source);
    Serial.print(" len=");
    Serial.print(frame.length);
    Serial.print(" data=");
    Serial.write(frame.payload, frame.length);
    Serial.println();
  }
}

void setup()
{
  pinMode(kLedPin, OUTPUT);
  pinMode(kRs485ReceiverEnablePin, OUTPUT);
  pinMode(kRs485DriverEnablePin, OUTPUT);
  digitalWrite(kRs485ReceiverEnablePin, LOW);
  digitalWrite(kRs485DriverEnablePin, LOW);
  Serial.begin(115200);
  BusSerial.begin(UanBus::BaudRate, SERIAL_8N1, kRs485RxPin, kRs485TxPin);
  delay(200);
  Serial.println("ESP32 Arduino PlatformIO project started");
  Serial.println("RS485 peer network ready");
  Network.onReceive(handleReceivedFrame, NULL);
  Discovery.sendEnumerationRequest(Network);
}

void loop()
{
  static bool led_on = false;
  static unsigned long last_toggle_ms = 0;
  static unsigned long last_announcement_ms = 0;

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
    const bool sent = Discovery.sendAnnouncement(Network);
    Serial.println(sent ? "RS485 broadcast sent" : "RS485 broadcast deferred");
  }
}
