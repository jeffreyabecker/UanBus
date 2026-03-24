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
  RUN_TEST(test_partial_write_failure_returns_false_and_releases_driver);
}
