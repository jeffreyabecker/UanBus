#include <unity.h>

#include <deque>
#include <stdint.h>
#include <vector>

#include "PanBusT.h"

namespace {

class FakeSerial {
 public:
  size_t write(const uint8_t* buffer, size_t size) {
    transmitted.insert(transmitted.end(), buffer, buffer + size);
    return size;
  }

  size_t readBytes(uint8_t* buffer, size_t length) {
    size_t count = 0;
    while (count < length && !received.empty()) {
      buffer[count++] = received.front();
      received.pop_front();
    }
    return count;
  }

  int available() { return static_cast<int>(received.size()); }

  void flush() {}

  void inject(const std::vector<uint8_t>& bytes) {
    received.insert(received.end(), bytes.begin(), bytes.end());
  }

  std::vector<uint8_t> takeTransmitted() {
    std::vector<uint8_t> bytes = transmitted;
    transmitted.clear();
    return bytes;
  }

 private:
  std::deque<uint8_t> received;
  std::vector<uint8_t> transmitted;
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

void transfer(FakeSerial& from, FakeSerial& to) {
  to.inject(from.takeTransmitted());
}

void test_available_reports_pending_payload_size(void) {
  FakeSerial sender_serial;
  FakeSerial receiver_serial;
  TestPanBusT sender(1, sender_serial, 7);
  TestPanBusT receiver(2, receiver_serial, 8);
  static const uint8_t payload[] = {'a', 'b', 'c', 'd', 'e'};

  TEST_ASSERT_TRUE(sender.send(2, payload, sizeof(payload)));
  transfer(sender_serial, receiver_serial);

  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), receiver.available());
}

void test_receive_copies_payload_and_metadata(void) {
  FakeSerial sender_serial;
  FakeSerial receiver_serial;
  TestPanBusT sender(1, sender_serial, 7);
  TestPanBusT receiver(2, receiver_serial, 8);
  static const uint8_t payload[] = {'p', 'i', 'n', 'g'};
  TestPanBusT::ReadResult result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(sender.send(2, payload, sizeof(payload)));
  transfer(sender_serial, receiver_serial);

  TEST_ASSERT_TRUE(receiver.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8(1, result.source);
  TEST_ASSERT_EQUAL_UINT8(2, result.destination);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.length);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.bytes_read);
  TEST_ASSERT_FALSE(result.truncated);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
  TEST_ASSERT_EQUAL_INT(0, receiver.available());
}

void test_receive_marks_truncation_for_small_buffers(void) {
  FakeSerial sender_serial;
  FakeSerial receiver_serial;
  TestPanBusT sender(1, sender_serial, 7);
  TestPanBusT receiver(2, receiver_serial, 8);
  static const uint8_t payload[] = {'1', '2', '3', '4', '5', '6'};
  uint8_t output[3] = {};
  TestPanBusT::ReadResult result;

  TEST_ASSERT_TRUE(sender.send(TestPanBusT::BroadcastId, payload, sizeof(payload)));
  transfer(sender_serial, receiver_serial);

  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), receiver.available());
  TEST_ASSERT_TRUE(receiver.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.length);
  TEST_ASSERT_EQUAL_UINT(sizeof(output), result.bytes_read);
  TEST_ASSERT_TRUE(result.truncated);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(output));
}

}  // namespace

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_available_reports_pending_payload_size);
  RUN_TEST(test_receive_copies_payload_and_metadata);
  RUN_TEST(test_receive_marks_truncation_for_small_buffers);
  return UNITY_END();
}