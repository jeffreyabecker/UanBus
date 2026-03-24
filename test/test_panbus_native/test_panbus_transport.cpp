#include <unity.h>

#include "panbus_test_support.h"

namespace {

void test_available_reports_pending_payload_size(void) {
  FakeSerial sender_serial;
  FakeSerial receiver_serial;
  TestPanBusT sender(1, sender_serial, 7);
  TestPanBusT receiver(2, receiver_serial, 8);
  static const uint8_t payload[] = {'a', 'b', 'c', 'd', 'e'};

  TEST_ASSERT_TRUE(sender.send(2, payload, sizeof(payload)));
  transfer_serial_bytes(sender_serial, receiver_serial);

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
  transfer_serial_bytes(sender_serial, receiver_serial);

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
  transfer_serial_bytes(sender_serial, receiver_serial);

  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), receiver.available());
  TEST_ASSERT_TRUE(receiver.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.length);
  TEST_ASSERT_EQUAL_UINT(sizeof(output), result.bytes_read);
  TEST_ASSERT_TRUE(result.truncated);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(output));
}

}  // namespace

void run_panbus_transport_tests() {
  RUN_TEST(test_available_reports_pending_payload_size);
  RUN_TEST(test_receive_copies_payload_and_metadata);
  RUN_TEST(test_receive_marks_truncation_for_small_buffers);
}
