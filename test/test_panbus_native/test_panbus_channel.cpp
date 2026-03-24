#include <unity.h>

#include <vector>

#include "panbus_test_support.h"

namespace {

std::vector<uint8_t> makeNoiseFrame() {
  TestFrameSpec frame;
  frame.source = 9;
  frame.destination = 9;
  frame.payload.push_back(0x55U);
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());
  return buildEncodedFrame(frame);
}

void scheduleBackoffNoise(SimulatedBus& bus, const std::vector<uint8_t>& noise) {
  static const uint32_t kTimesUs[] = {500U, 1400U, 2800U, 5200U, 9400U};
  for (size_t index = 0; index < sizeof(kTimesUs) / sizeof(kTimesUs[0]); ++index) {
    scheduleExternalInjection(bus, kTimesUs[index], noise);
  }
}

void test_send_fails_when_idle_window_never_opens(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'i', 'd', 'l', 'e'};
  const std::vector<uint8_t> noise = makeNoiseFrame();

  for (uint32_t time_us = 50; time_us < 12000; time_us += 150) {
    scheduleExternalInjection(fixture.bus, time_us, noise);
  }

  TEST_ASSERT_FALSE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_send_retries_after_backoff_interruption(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'r', 'e', 't', 'r', 'y'};
  const std::vector<uint8_t> noise = makeNoiseFrame();

  TestRuntime::queueRandom(1);
  TestRuntime::queueRandom(0);
  scheduleExternalInjection(fixture.bus, 500, noise);

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), fixture.second.bus.available());
  TEST_ASSERT_EQUAL_UINT(2, fixture.bus.transmissions().size());
  TEST_ASSERT_EQUAL_UINT(static_cast<size_t>(-1), fixture.bus.transmissions()[0].sender_index);
  TEST_ASSERT_EQUAL_UINT(fixture.first.serial.endpointIndex(), fixture.bus.transmissions()[1].sender_index);
  TEST_ASSERT_TRUE(fixture.bus.transmissions()[1].time_us > fixture.bus.transmissions()[0].time_us);
}

void test_retry_exhaustion_returns_failure_after_repeated_interference(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'f', 'a', 'i', 'l'};
  const std::vector<uint8_t> noise = makeNoiseFrame();

  TestRuntime::queueRandom(1);
  TestRuntime::queueRandom(2);
  TestRuntime::queueRandom(4);
  TestRuntime::queueRandom(8);
  TestRuntime::queueRandom(16);
  scheduleBackoffNoise(fixture.bus, noise);

  TEST_ASSERT_FALSE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
  TEST_ASSERT_EQUAL_UINT(5, TestRuntime::randomHistory().size());
}

void test_backoff_growth_uses_expected_contention_windows(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'w', 'i', 'n'};
  const std::vector<uint8_t> noise = makeNoiseFrame();

  TestRuntime::queueRandom(1);
  TestRuntime::queueRandom(2);
  TestRuntime::queueRandom(4);
  TestRuntime::queueRandom(8);
  TestRuntime::queueRandom(16);
  scheduleBackoffNoise(fixture.bus, noise);

  TEST_ASSERT_FALSE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(2, TestRuntime::randomHistory()[0].upper_bound);
  TEST_ASSERT_EQUAL_INT(3, TestRuntime::randomHistory()[1].upper_bound);
  TEST_ASSERT_EQUAL_INT(5, TestRuntime::randomHistory()[2].upper_bound);
  TEST_ASSERT_EQUAL_INT(9, TestRuntime::randomHistory()[3].upper_bound);
  TEST_ASSERT_EQUAL_INT(17, TestRuntime::randomHistory()[4].upper_bound);
}

void test_busy_receiver_during_backoff_prevents_immediate_transmit(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'b', 'u', 's', 'y'};
  const std::vector<uint8_t> noise = makeNoiseFrame();

  TestRuntime::queueRandom(1);
  TestRuntime::queueRandom(0);
  scheduleExternalInjection(fixture.bus, 500, noise);

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT(2, fixture.bus.transmissions().size());
  TEST_ASSERT_EQUAL_UINT(static_cast<size_t>(-1), fixture.bus.transmissions()[0].sender_index);
  TEST_ASSERT_EQUAL_UINT(fixture.first.serial.endpointIndex(), fixture.bus.transmissions()[1].sender_index);
}

void test_partial_write_failure_returns_false_and_releases_driver(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'s', 'h', 'o', 'r', 't'};
  const std::vector<PinWriteEvent>& pin_history_before = TestRuntime::pinHistory();
  (void)pin_history_before;

  fixture.faults.limitWriteResult(1);
  fixture.faults.truncateDelivery(1);

  TEST_ASSERT_FALSE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
  TEST_ASSERT_FALSE(TestRuntime::pinHistory().empty());
  TEST_ASSERT_EQUAL_INT(7, TestRuntime::pinHistory().back().pin);
  TEST_ASSERT_EQUAL_INT(0, TestRuntime::pinHistory().back().value);
}

}  // namespace

void run_panbus_channel_tests() {
  RUN_TEST(test_send_fails_when_idle_window_never_opens);
  RUN_TEST(test_send_retries_after_backoff_interruption);
  RUN_TEST(test_retry_exhaustion_returns_failure_after_repeated_interference);
  RUN_TEST(test_backoff_growth_uses_expected_contention_windows);
  RUN_TEST(test_busy_receiver_during_backoff_prevents_immediate_transmit);
  RUN_TEST(test_partial_write_failure_returns_false_and_releases_driver);
}
