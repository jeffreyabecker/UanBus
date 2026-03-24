#include <unity.h>

#include "BufferdPanBusT.h"
#include "panbus_test_support.h"

namespace {

struct CountingMutex {
  int lock_count = 0;
  int unlock_count = 0;

  void lock() { ++lock_count; }

  void unlock() { ++unlock_count; }
};

typedef BufferdPanBusT<TestPanBusT, PanBusNoOpMutex, 4U, 4U> TestBufferdPanBusT;
typedef BufferdPanBusT<TestPanBusT, CountingMutex, 4U, 4U> GuardedBufferdPanBusT;

void test_buffered_send_delivers_payload(void) {
  TwoNodeFixture fixture;
  TestBufferdPanBusT first(
      fixture.first.bus.nodeId(), fixture.first.serial, fixture.first.serial.driverEnablePin());
  TestBufferdPanBusT second(
      fixture.second.bus.nodeId(), fixture.second.serial, fixture.second.serial.driverEnablePin());
  static const uint8_t payload[] = {'q', 'u', 'e', 'u', 'e'};
  TestBufferdPanBusT::ReadResult result;
  uint8_t output[TestBufferdPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(first.send(2, payload, sizeof(payload)));

  second.poll();
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), second.available());
  TEST_ASSERT_TRUE(second.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_buffered_receive_queues_multiple_frames(void) {
  TwoNodeFixture fixture;
  TestBufferdPanBusT first(
      fixture.first.bus.nodeId(), fixture.first.serial, fixture.first.serial.driverEnablePin());
  TestBufferdPanBusT second(
      fixture.second.bus.nodeId(), fixture.second.serial, fixture.second.serial.driverEnablePin());
  static const uint8_t first_payload[] = {'o', 'n', 'e'};
  static const uint8_t second_payload[] = {'t', 'w', 'o'};
  TestBufferdPanBusT::ReadResult result;
  uint8_t output[TestBufferdPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(first.send(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_TRUE(first.send(2, second_payload, sizeof(second_payload)));

  second.poll();

  TEST_ASSERT_EQUAL_UINT(2, second.bufferedReceiveCount());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(first_payload)), second.available());
  TEST_ASSERT_TRUE(second.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(first_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(first_payload, output, sizeof(first_payload));

  memset(output, 0, sizeof(output));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(second_payload)), second.available());
  TEST_ASSERT_TRUE(second.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(second_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_payload, output, sizeof(second_payload));
}

void test_send_stays_buffered_when_bus_is_busy(void) {
  TwoNodeFixture fixture;
  TestBufferdPanBusT first(
      fixture.first.bus.nodeId(), fixture.first.serial, fixture.first.serial.driverEnablePin());
  TestBufferdPanBusT second(
      fixture.second.bus.nodeId(), fixture.second.serial, fixture.second.serial.driverEnablePin());
  static const uint8_t payload[] = {'w', 'a', 'i', 't'};
  TestBufferdPanBusT::ReadResult result;
  uint8_t output[TestBufferdPanBusT::MaxPayloadSize] = {};
  TestFrameSpec noise_frame;

  noise_frame.source = 9;
  noise_frame.destination = 9;
  noise_frame.payload.push_back(0x55U);
  noise_frame.declared_length = static_cast<uint16_t>(noise_frame.payload.size());

  for (uint32_t time_us = 50U; time_us < 12000U; time_us += 150U) {
    scheduleExternalInjection(fixture.bus, time_us, buildEncodedFrame(noise_frame));
  }

  TEST_ASSERT_TRUE(first.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT(1, first.queuedSendCount());
  TEST_ASSERT_EQUAL_INT(0, second.available());

  first.poll();
  second.poll();

  TEST_ASSERT_EQUAL_UINT(0, first.queuedSendCount());
  TEST_ASSERT_TRUE(second.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_guard_is_used_for_buffer_access(void) {
  TwoNodeFixture fixture;
  GuardedBufferdPanBusT first(
      fixture.first.bus.nodeId(), fixture.first.serial, fixture.first.serial.driverEnablePin());
  GuardedBufferdPanBusT second(
      fixture.second.bus.nodeId(), fixture.second.serial, fixture.second.serial.driverEnablePin());
  static const uint8_t payload[] = {'l', 'o', 'c', 'k'};
  GuardedBufferdPanBusT::ReadResult result;
  uint8_t output[GuardedBufferdPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(first.send(2, payload, sizeof(payload)));
  TEST_ASSERT_TRUE(first.mutex().lock_count > 0);
  TEST_ASSERT_EQUAL_INT(first.mutex().lock_count, first.mutex().unlock_count);

  second.poll();
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), second.available());
  TEST_ASSERT_TRUE(second.receive(result, output));
  TEST_ASSERT_TRUE(second.mutex().lock_count > 0);
  TEST_ASSERT_EQUAL_INT(second.mutex().lock_count, second.mutex().unlock_count);
}

}  // namespace

void run_panbus_buffered_tests() {
  RUN_TEST(test_buffered_send_delivers_payload);
  RUN_TEST(test_buffered_receive_queues_multiple_frames);
  RUN_TEST(test_send_stays_buffered_when_bus_is_busy);
  RUN_TEST(test_guard_is_used_for_buffer_access);
}