#include <Arduino.h>

#include "PanBus.h"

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
  constexpr int kRs485DriverEnablePin = 4;
  constexpr uint8_t kNodeId = 1;

  HardwareSerial BusSerial(2);
  PanBus Network(kNodeId, BusSerial, kRs485DriverEnablePin);
}

void setup()
{
  pinMode(kLedPin, OUTPUT);
  pinMode(kRs485DriverEnablePin, OUTPUT);
  digitalWrite(kRs485DriverEnablePin, LOW);
  Serial.begin(115200);
  BusSerial.begin(PanBus::BaudRate, SERIAL_8N1, kRs485RxPin, kRs485TxPin);
  delay(200);
  Serial.println("ESP32 Arduino PlatformIO project started");
  Serial.println("RS485 peer network ready");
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
    static const uint8_t kAnnouncement[] = "peer-serial hello";
    last_announcement_ms = now_ms;
    const bool sent =
        Network.send(PanBus::BroadcastId, kAnnouncement, sizeof(kAnnouncement) - 1U);
    Serial.println(sent ? "RS485 broadcast sent" : "RS485 broadcast deferred");
  }

  PanBus::ReadResult packet;
  uint8_t payload[PanBus::MaxPayloadSize];
  if (Network.receive(packet, payload))
  {
    Serial.print("RX from ");
    Serial.print(packet.source);
    Serial.print(" len=");
    Serial.print(packet.length);
    Serial.print(" data=");
    Serial.write(payload, packet.bytes_read);
    Serial.println();
  }
}
