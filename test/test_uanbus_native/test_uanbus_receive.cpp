#include <unity.h>

#include <vector>

#include "uanbus_test_support.h"

namespace {

struct CountingLockGuard {
  CountingLockGuard() { ++construction_count_; }
  ~CountingLockGuard() { ++destruction_count_; }

  bool acquired() const { return true; }

  CountingLockGuard(const CountingLockGuard&) = delete;
  CountingLockGuard& operator=(const CountingLockGuard&) = delete;
  CountingLockGuard(CountingLockGuard&&) {}
  CountingLockGuard& operator=(CountingLockGuard&&) = delete;

  static void reset() {
    construction_count_ = 0;
    destruction_count_ = 0;
  }

  static size_t constructionCount() { return construction_count_; }
  static size_t destructionCount() { return destruction_count_; }

  static size_t construction_count_;
  static size_t destruction_count_;
};

size_t CountingLockGuard::construction_count_ = 0;
size_t CountingLockGuard::destruction_count_ = 0;

struct CountingLock {
  CountingLockGuard lock() { return CountingLockGuard(); }
};

struct RejectingLockGuard {
  bool acquired() const { return false; }
};

struct RejectingLock {
  RejectingLockGuard lock() { return RejectingLockGuard(); }
};

using GuardedTwoNodeFixture = TwoNodeFixtureT<uint8_t,
                       uint16_t,
                       CountingLock>;

using RejectedTwoNodeFixture = TwoNodeFixtureT<uint8_t,
                        uint16_t,
                        RejectingLock>;

std::vector<uint8_t> makeCorruptedWireFrame(const TestFrameSpec& frame) {
  std::vector<uint8_t> encoded = buildEncodedFrame(frame);
  if (!encoded.empty()) {
    encoded.back() ^= 0x01U;
  }
  return encoded;
}

void test_zero_length_payload_frame_is_received(void) {
  TwoNodeFixture fixture;
  static const uint8_t placeholder[] = {0};
  TestUanBusT::PacketView result;
  uint8_t output[1] = {0xFFU};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, placeholder, 0));
  fixture.second.bus.poll();
  result.payload = output;
  result.length = 0;
  TEST_ASSERT_EQUAL_UINT(0, fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT(0, result.length);
}

void test_maximum_payload_round_trip(void) {
  TwoNodeFixture fixture;
  std::vector<uint8_t> payload(TestUanBusT::MaxPayloadSize);
  std::vector<uint8_t> output(TestUanBusT::MaxPayloadSize);
  TestUanBusT::PacketView result;

  for (size_t index = 0; index < payload.size(); ++index) {
    payload[index] = static_cast<uint8_t>(index & 0xFFU);
  }

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload.data(), payload.size()));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(payload.size()), fixture.second.bus.available());
  result.payload = output.data();
  result.length = output.size();
  TEST_ASSERT_EQUAL_UINT(payload.size(), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT(payload.size(), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload.data(), output.data(), payload.size());
}

void test_escaped_payload_bytes_round_trip(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {0x7EU, 0x7DU, 'x'};
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_receive_recovers_after_timeout_from_truncated_frame(void) {
  TwoNodeFixture fixture;
  static const uint8_t first_payload[] = {'b', 'a', 'd'};
  static const uint8_t second_payload[] = {'g', 'o', 'o', 'd'};
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  fixture.faults.truncateDelivery(3);
  TEST_ASSERT_TRUE(fixture.first.bus.send(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());

  fixture.faults.reset();
  fixture.advance(2000);
  fixture.second.bus.poll();

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, second_payload, sizeof(second_payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(second_payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_payload, output, sizeof(second_payload));
}

void test_poll_only_receive_progression_handles_bytewise_arrival(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};
  frame.source = 9;
  frame.destination = 2;
  frame.payload.push_back('s');
  frame.payload.push_back('l');
  frame.payload.push_back('o');
  frame.payload.push_back('w');
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());
  const std::vector<uint8_t> encoded = buildEncodedFrame(frame);

  for (size_t index = 0; index < encoded.size(); ++index) {
    scheduleExternalInjection(fixture.bus,
                              static_cast<uint32_t>((index + 1U) * 100U),
                              std::vector<uint8_t>(1U, encoded[index]));
  }

  for (size_t index = 0; index < encoded.size() - 1U; ++index) {
    fixture.advance(100U);
    fixture.second.bus.poll();
    TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
  }

  fixture.advance(100U);
  TEST_ASSERT_EQUAL_INT(4, fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(frame.payload.size(), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(frame.payload.data(), output, frame.payload.size());
}

void test_multiple_frames_in_one_serial_drain_keep_only_first_pending_packet(void) {
  TwoNodeFixture fixture;
  TestFrameSpec first_frame;
  TestFrameSpec second_frame;
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};
  std::vector<uint8_t> encoded;

  first_frame.source = 9;
  first_frame.destination = 2;
  first_frame.payload.assign({'o', 'n', 'e'});
  first_frame.declared_length = static_cast<uint16_t>(first_frame.payload.size());

  second_frame.source = 9;
  second_frame.destination = 2;
  second_frame.payload.assign({'t', 'w', 'o'});
  second_frame.declared_length = static_cast<uint16_t>(second_frame.payload.size());

  encoded = buildEncodedFrame(first_frame);
  {
    const std::vector<uint8_t> second_encoded = buildEncodedFrame(second_frame);
    encoded.insert(encoded.end(), second_encoded.begin(), second_encoded.end());
  }

  fixture.bus.injectExternal(encoded);

  TEST_ASSERT_EQUAL_INT(static_cast<int>(first_frame.payload.size()), fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(first_frame.payload.size(), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT(first_frame.payload.size(), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(first_frame.payload.data(), output, first_frame.payload.size());

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_receive_buffer_drops_frames_while_packet_is_pending(void) {
  TwoNodeFixture fixture;
  static const uint8_t first_payload[] = {'1'};
  static const uint8_t second_payload[] = {'2'};
  static const uint8_t third_payload[] = {'3'};
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_TRUE(fixture.first.bus.send(2, second_payload, sizeof(second_payload)));
  TEST_ASSERT_TRUE(fixture.first.bus.send(2, third_payload, sizeof(third_payload)));

  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(first_payload)), fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(first_payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT(sizeof(first_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(first_payload, output, sizeof(first_payload));

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_external_byte_ingest_accepts_one_byte_at_a_time(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  frame.source = 9;
  frame.destination = 2;
  frame.payload.assign({'i', 'n', 'g', 'e', 's', 't'});
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());

  const std::vector<uint8_t> encoded = buildEncodedFrame(frame);
  for (size_t index = 0; index < encoded.size() - 1U; ++index) {
    TEST_ASSERT_TRUE(fixture.second.bus.ingestReceivedByte(encoded[index]));
    TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
  }

  TEST_ASSERT_TRUE(fixture.second.bus.ingestReceivedByte(encoded.back()));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(frame.payload.size()), fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(frame.payload.size(), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT(frame.payload.size(), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(frame.payload.data(), output, frame.payload.size());
}

void test_isr_byte_ingest_accepts_one_byte_at_a_time(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  frame.source = 9;
  frame.destination = 2;
  frame.payload.assign({'i', 's', 'r'});
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());

  const std::vector<uint8_t> encoded = buildEncodedFrame(frame);
  for (size_t index = 0; index < encoded.size(); ++index) {
    TEST_ASSERT_TRUE(fixture.second.bus.ingestReceivedByteFromIsr(
        encoded[index], static_cast<uint32_t>((index + 1U) * 100U)));
  }

  TEST_ASSERT_EQUAL_INT(static_cast<int>(frame.payload.size()), fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(frame.payload.size(), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT(frame.payload.size(), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(frame.payload.data(), output, frame.payload.size());
}

void test_isr_receive_recovers_after_timeout_from_truncated_frame(void) {
  TwoNodeFixture fixture;
  TestFrameSpec truncated_frame;
  TestFrameSpec valid_frame;
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  truncated_frame.source = 9;
  truncated_frame.destination = 2;
  truncated_frame.payload.assign({'b', 'a', 'd'});
  truncated_frame.declared_length = static_cast<uint16_t>(truncated_frame.payload.size());

  valid_frame.source = 9;
  valid_frame.destination = 2;
  valid_frame.payload.assign({'g', 'o', 'o', 'd'});
  valid_frame.declared_length = static_cast<uint16_t>(valid_frame.payload.size());

  std::vector<uint8_t> encoded = buildEncodedFrame(truncated_frame);
  encoded.pop_back();
  for (size_t index = 0; index < encoded.size(); ++index) {
    TEST_ASSERT_TRUE(fixture.second.bus.ingestReceivedByteFromIsr(
        encoded[index], 100U + static_cast<uint32_t>(index) * 50U));
  }

  fixture.advance(1000U);
  fixture.second.bus.poll();
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());

  encoded = buildEncodedFrame(valid_frame);
  for (size_t index = 0; index < encoded.size(); ++index) {
    TEST_ASSERT_TRUE(fixture.second.bus.ingestReceivedByteFromIsr(
        encoded[index], 1500U + static_cast<uint32_t>(index) * 50U));
  }

  TEST_ASSERT_EQUAL_INT(static_cast<int>(valid_frame.payload.size()), fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(valid_frame.payload.size(), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(valid_frame.payload.data(), output, valid_frame.payload.size());
}

void test_isr_receive_ignores_self_echo_frames(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;

  frame.source = 2;
  frame.destination = 2;
  frame.payload.assign({'e', 'c', 'h', 'o'});
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());

  const std::vector<uint8_t> encoded = buildEncodedFrame(frame);
  for (size_t index = 0; index < encoded.size(); ++index) {
    TEST_ASSERT_TRUE(fixture.second.bus.ingestReceivedByteFromIsr(
        encoded[index], static_cast<uint32_t>((index + 1U) * 25U)));
  }

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_isr_receive_ignores_wrong_destination(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;

  frame.source = 9;
  frame.destination = 5;
  frame.payload.assign({'n', 'o'});
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());

  const std::vector<uint8_t> encoded = buildEncodedFrame(frame);
  for (size_t index = 0; index < encoded.size(); ++index) {
    TEST_ASSERT_TRUE(fixture.second.bus.ingestReceivedByteFromIsr(
        encoded[index], static_cast<uint32_t>((index + 1U) * 25U)));
  }

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_isr_receive_drops_corrupted_frame_and_accepts_next_valid_frame(void) {
  TwoNodeFixture fixture;
  TestFrameSpec corrupted_frame;
  TestFrameSpec valid_frame;
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  corrupted_frame.source = 9;
  corrupted_frame.destination = 2;
  corrupted_frame.payload.assign({'b', 'a', 'd'});
  corrupted_frame.declared_length = static_cast<uint16_t>(corrupted_frame.payload.size());

  valid_frame.source = 9;
  valid_frame.destination = 2;
  valid_frame.payload.assign({'o', 'k'});
  valid_frame.declared_length = static_cast<uint16_t>(valid_frame.payload.size());

  scheduleIsrByteInjection(fixture.second.bus,
                           100U,
                           makeCorruptedWireFrame(corrupted_frame),
                           20U);
  scheduleIsrByteInjection(fixture.second.bus,
                           800U,
                           buildEncodedFrame(valid_frame),
                           20U);
  fixture.advance(1500U);

  TEST_ASSERT_EQUAL_INT(static_cast<int>(valid_frame.payload.size()), fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(valid_frame.payload.size(), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT(valid_frame.payload.size(), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(valid_frame.payload.data(), output, valid_frame.payload.size());
}

void test_custom_lock_provider_acquires_guard_for_foreground_receive_paths(void) {
  GuardedTwoNodeFixture fixture(1, 2);
  static const uint8_t payload[] = {'l', 'o', 'c', 'k'};
  UanBusTestType<uint8_t,
                 uint16_t,
                 CountingLock>::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  CountingLockGuard::reset();

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
  TEST_ASSERT_TRUE(CountingLockGuard::constructionCount() > 0);
  TEST_ASSERT_EQUAL_UINT(CountingLockGuard::constructionCount(),
                         CountingLockGuard::destructionCount());
}

void test_custom_lock_provider_acquires_guard_for_isr_receive_path(void) {
  GuardedTwoNodeFixture fixture(1, 2);
  TestFrameSpec frame;
  UanBusTestType<uint8_t,
                 uint16_t,
                 CountingLock>::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  frame.source = 9;
  frame.destination = 2;
  frame.payload.assign({'i', 'r', 'q'});
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());

  CountingLockGuard::reset();

  const std::vector<uint8_t> encoded = buildEncodedFrame(frame);
  for (size_t index = 0; index < encoded.size(); ++index) {
    TEST_ASSERT_TRUE(fixture.second.bus.ingestReceivedByteFromIsr(
        encoded[index], static_cast<uint32_t>((index + 1U) * 75U)));
  }

  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(frame.payload.size(), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(frame.payload.data(), output, frame.payload.size());
  TEST_ASSERT_TRUE(CountingLockGuard::constructionCount() > 0);
  TEST_ASSERT_EQUAL_UINT(CountingLockGuard::constructionCount(),
                         CountingLockGuard::destructionCount());
}

void test_receive_paths_do_not_progress_when_lock_is_not_acquired(void) {
  RejectedTwoNodeFixture fixture(1, 2);
  TestFrameSpec frame;
  UanBusTestType<uint8_t,
                 uint16_t,
                 RejectingLock>::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  frame.source = 9;
  frame.destination = 2;
  frame.payload.assign({'n', 'o'});
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());

  fixture.bus.injectExternal(buildEncodedFrame(frame));

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(0, fixture.second.bus.receive(result));

  const std::vector<uint8_t> encoded = buildEncodedFrame(frame);
  TEST_ASSERT_FALSE(
      fixture.second.bus.ingestReceivedByteFromIsr(encoded[0], 100U));
}

}  // namespace

void run_uanbus_receive_tests() {
  RUN_TEST(test_zero_length_payload_frame_is_received);
  RUN_TEST(test_maximum_payload_round_trip);
  RUN_TEST(test_escaped_payload_bytes_round_trip);
  RUN_TEST(test_receive_recovers_after_timeout_from_truncated_frame);
  RUN_TEST(test_poll_only_receive_progression_handles_bytewise_arrival);
  RUN_TEST(test_multiple_frames_in_one_serial_drain_keep_only_first_pending_packet);
  RUN_TEST(test_receive_buffer_drops_frames_while_packet_is_pending);
  RUN_TEST(test_external_byte_ingest_accepts_one_byte_at_a_time);
  RUN_TEST(test_isr_byte_ingest_accepts_one_byte_at_a_time);
  RUN_TEST(test_isr_receive_recovers_after_timeout_from_truncated_frame);
  RUN_TEST(test_isr_receive_ignores_self_echo_frames);
  RUN_TEST(test_isr_receive_ignores_wrong_destination);
  RUN_TEST(test_isr_receive_drops_corrupted_frame_and_accepts_next_valid_frame);
  RUN_TEST(test_custom_lock_provider_acquires_guard_for_foreground_receive_paths);
  RUN_TEST(test_custom_lock_provider_acquires_guard_for_isr_receive_path);
  RUN_TEST(test_receive_paths_do_not_progress_when_lock_is_not_acquired);
}
