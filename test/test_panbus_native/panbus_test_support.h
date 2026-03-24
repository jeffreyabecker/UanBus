#pragma once

#include <deque>
#include <stdint.h>
#include <vector>

#include "PanBusT.h"

class FakeSerial {
 public:
  size_t write(const uint8_t* buffer, size_t size) {
    transmitted_.insert(transmitted_.end(), buffer, buffer + size);
    return size;
  }

  size_t readBytes(uint8_t* buffer, size_t length) {
    size_t count = 0;
    while (count < length && !received_.empty()) {
      buffer[count++] = received_.front();
      received_.pop_front();
    }
    return count;
  }

  int available() { return static_cast<int>(received_.size()); }

  void flush() {}

  void inject(const std::vector<uint8_t>& bytes) {
    received_.insert(received_.end(), bytes.begin(), bytes.end());
  }

  std::vector<uint8_t> takeTransmitted() {
    std::vector<uint8_t> bytes = transmitted_;
    transmitted_.clear();
    return bytes;
  }

 private:
  std::deque<uint8_t> received_;
  std::vector<uint8_t> transmitted_;
};

class FakeGpio {
 public:
  FakeGpio() : now_us_(0), level_(0) {}

  int digitalRead(int) { return level_; }

  void digitalWrite(int, int value) { level_ = value; }

  int high() const { return 1; }

  int low() const { return 0; }

  uint32_t micros() const {
    ++now_us_;
    return now_us_;
  }

  void delayMicroseconds(uint32_t duration_us) const { now_us_ += duration_us; }

  void randomSeed(unsigned long seed) const { now_us_ ^= static_cast<uint32_t>(seed); }

  long random(long) const { return 0; }

 private:
  mutable uint32_t now_us_;
  int level_;
};

typedef PanBusT<115200, FakeSerial, FakeGpio, uint8_t, 128, uint16_t> TestPanBusT;

inline void transfer_serial_bytes(FakeSerial& from, FakeSerial& to) {
  to.inject(from.takeTransmitted());
}

void run_panbus_transport_tests();
