#include <unity.h>

#include <vector>

#include "panbus_test_support.h"

namespace {

using DropOldestQueueFixture = TwoNodeFixtureT<uint8_t,
                                              uint16_t,
                                              panbus_detail::DropOldestTxQueueFullPolicy>;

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

using GuardedChannelFixture = TwoNodeFixtureT<uint8_t,
                       uint16_t,
                       panbus_detail::FailTxQueueFullPolicy,
                       CountingLock>;

using RejectedChannelFixture = TwoNodeFixtureT<uint8_t,
                        uint16_t,
                        panbus_detail::FailTxQueueFullPolicy,
                        RejectingLock>;

bool bytesEqual(const uint8_t* left, const uint8_t* right, size_t size) {
  for (size_t index = 0; index < size; ++index) {
    if (left[index] != right[index]) {
      return false;
    }
  }
  return true;
}

std::vector<uint8_t> readAllSerialBytes(SimulatedBusSerial& serial) {
  std::vector<uint8_t> bytes(static_cast<size_t>(serial.available()));
  if (!bytes.empty()) {
    TEST_ASSERT_EQUAL_UINT(bytes.size(), serial.readBytes(bytes.data(), bytes.size()));
  }
  return bytes;
}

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

void test_queue_send_flushes_one_encoded_frame(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'q', 'u', 'e', 'u', 'e'};
  TestPanBusT::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT(1, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_EQUAL_UINT(0, fixture.first.bus.queuedSendCount());

  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_queued_frames_flush_in_fifo_order_and_keep_echo_with_pending_tail(void) {
  TwoNodeFixture fixture;
  static const uint8_t first_payload[] = {'f', 'i', 'r', 's', 't'};
  static const uint8_t second_payload[] = {'s', 'e', 'c', 'o', 'n', 'd'};
  TestPanBusT::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};
  TestFrameSpec expected_first_frame;

  expected_first_frame.source = 1;
  expected_first_frame.destination = 2;
  expected_first_frame.payload.assign(first_payload, first_payload + sizeof(first_payload));
  expected_first_frame.declared_length = static_cast<uint16_t>(expected_first_frame.payload.size());

  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, second_payload, sizeof(second_payload)));
  TEST_ASSERT_EQUAL_UINT(2, fixture.first.bus.queuedSendCount());

  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_EQUAL_UINT(1, fixture.first.bus.queuedSendCount());

  const std::vector<uint8_t> sender_wire = readAllSerialBytes(fixture.first.serial);
  const std::vector<uint8_t> expected_first_wire = buildEncodedFrame(expected_first_frame);
  TEST_ASSERT_EQUAL_UINT(expected_first_wire.size(), sender_wire.size());
  TEST_ASSERT_TRUE(bytesEqual(expected_first_wire.data(), sender_wire.data(), sender_wire.size()));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(first_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(first_payload, output, sizeof(first_payload));

  memset(output, 0, sizeof(output));
  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_EQUAL_UINT(0, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(second_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_payload, output, sizeof(second_payload));
}

void test_queue_send_accepts_public_packet_type(void) {
  TwoNodeFixture fixture;
  TestPanBusT::PacketView packet = {};
  TestPanBusT::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};
  static const uint8_t payload[] = {'p', 'k', 't'};

  packet.source = 99;
  packet.destination = 2;
  packet.sequence = 0x34U;
  packet.length = sizeof(payload);
  packet.payload = payload;

  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(packet));
  TEST_ASSERT_EQUAL_UINT(1, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(1, result.source);
  TEST_ASSERT_EQUAL_UINT(2, result.destination);
  TEST_ASSERT_EQUAL_UINT8(0x34U, result.sequence);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_queue_send_fails_when_frame_queue_is_full(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'f'};

  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, payload, sizeof(payload)));
  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, payload, sizeof(payload)));
  TEST_ASSERT_FALSE(fixture.first.bus.queueSend(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT(2, fixture.first.bus.queuedSendCount());
}

void test_queue_send_can_use_drop_oldest_full_policy(void) {
  DropOldestQueueFixture fixture(1, 2);
  static const uint8_t first_payload[] = {'o', 'l', 'd'};
  static const uint8_t second_payload[] = {'m', 'i', 'd'};
  static const uint8_t third_payload[] = {'n', 'e', 'w'};
  PanBusTestType<uint8_t, uint16_t, panbus_detail::DropOldestTxQueueFullPolicy>::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, second_payload, sizeof(second_payload)));
  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, third_payload, sizeof(third_payload)));
  TEST_ASSERT_EQUAL_UINT(2, fixture.first.bus.queuedSendCount());

  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_payload, output, sizeof(second_payload));

  memset(output, 0, sizeof(output));
  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(third_payload, output, sizeof(third_payload));
}

void test_queued_flush_retries_after_backoff_and_preserves_following_frame(void) {
  TwoNodeFixture fixture;
  static const uint8_t first_payload[] = {'r', 'e', 't', 'r', 'y'};
  static const uint8_t second_payload[] = {'n', 'e', 'x', 't'};
  const std::vector<uint8_t> noise = makeNoiseFrame();
  TestPanBusT::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, second_payload, sizeof(second_payload)));

  TestRuntime::queueRandom(1);
  TestRuntime::queueRandom(0);
  scheduleExternalInjection(fixture.bus, 500U, noise);

  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_EQUAL_UINT(1, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_EQUAL_UINT(2, fixture.bus.transmissions().size());
  TEST_ASSERT_EQUAL_UINT(static_cast<size_t>(-1), fixture.bus.transmissions()[0].sender_index);
  TEST_ASSERT_EQUAL_UINT(fixture.first.serial.endpointIndex(), fixture.bus.transmissions()[1].sender_index);

  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(first_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(first_payload, output, sizeof(first_payload));

  memset(output, 0, sizeof(output));
  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_EQUAL_UINT(0, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(second_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_payload, output, sizeof(second_payload));
}

void test_queued_flush_partial_write_discards_failed_frame_and_keeps_tail(void) {
  TwoNodeFixture fixture;
  static const uint8_t first_payload[] = {'b', 'a', 'd'};
  static const uint8_t second_payload[] = {'g', 'o', 'o', 'd'};
  TestPanBusT::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, second_payload, sizeof(second_payload)));
  TEST_ASSERT_EQUAL_UINT(2, fixture.first.bus.queuedSendCount());

  fixture.faults.limitWriteResult(1);
  fixture.faults.truncateDelivery(1);

  TEST_ASSERT_FALSE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_EQUAL_UINT(1, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
  TEST_ASSERT_FALSE(TestRuntime::pinHistory().empty());
  TEST_ASSERT_EQUAL_INT(7, TestRuntime::pinHistory().back().pin);
  TEST_ASSERT_EQUAL_INT(0, TestRuntime::pinHistory().back().value);

  fixture.faults.reset();

  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_EQUAL_UINT(0, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(second_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_payload, output, sizeof(second_payload));
}

void test_custom_lock_provider_acquires_guard_for_transmit_paths(void) {
  GuardedChannelFixture fixture(1, 2);
  static const uint8_t queued_payload[] = {'q', 'u', 'e'};
  static const uint8_t direct_payload[] = {'t', 'x'};
  PanBusTestType<uint8_t,
                 uint16_t,
                 panbus_detail::FailTxQueueFullPolicy,
                 CountingLock>::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};

  CountingLockGuard::reset();

  TEST_ASSERT_TRUE(fixture.first.bus.queueSend(2, queued_payload, sizeof(queued_payload)));
  TEST_ASSERT_EQUAL_UINT(1, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_TRUE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(queued_payload, output, sizeof(queued_payload));

  memset(output, 0, sizeof(output));
  TEST_ASSERT_TRUE(fixture.first.bus.send(2, direct_payload, sizeof(direct_payload)));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(direct_payload, output, sizeof(direct_payload));

  TEST_ASSERT_TRUE(CountingLockGuard::constructionCount() > 0);
  TEST_ASSERT_EQUAL_UINT(CountingLockGuard::constructionCount(),
                         CountingLockGuard::destructionCount());
}

void test_transmit_paths_do_not_progress_when_lock_is_not_acquired(void) {
  RejectedChannelFixture fixture(1, 2);
  static const uint8_t payload[] = {'n', 'o'};

  TEST_ASSERT_FALSE(fixture.first.bus.queueSend(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT(0, fixture.first.bus.queuedSendCount());
  TEST_ASSERT_FALSE(fixture.first.bus.flushQueuedSend());
  TEST_ASSERT_FALSE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT(0, fixture.bus.transmissions().size());
}

void test_sender_serial_receives_its_own_wire_bytes(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'e', 'c', 'h', 'o'};
  TestFrameSpec expected_frame;

  expected_frame.source = 1;
  expected_frame.destination = 2;
  expected_frame.payload.assign(payload, payload + sizeof(payload));
  expected_frame.declared_length = static_cast<uint16_t>(expected_frame.payload.size());

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));

  const std::vector<uint8_t> sender_wire = readAllSerialBytes(fixture.first.serial);
  const std::vector<uint8_t> expected_wire = buildEncodedFrame(expected_frame);
  TEST_ASSERT_EQUAL_UINT(expected_wire.size(), sender_wire.size());
  TEST_ASSERT_TRUE(bytesEqual(expected_wire.data(), sender_wire.data(), sender_wire.size()));
  TEST_ASSERT_EQUAL_INT(0, fixture.first.bus.available());
}

void test_simultaneous_writes_corrupt_shared_bus_bytes(void) {
  ThreeNodeFixture fixture;
  static const uint8_t first_bytes[] = {0x7EU, 0x11U, 0x22U};
  static const uint8_t second_bytes[] = {0x7EU, 0x99U, 0x88U, 0x77U, 0x66U};

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 1);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 1);

  TEST_ASSERT_EQUAL_UINT(sizeof(first_bytes), fixture.first.serial.write(first_bytes, sizeof(first_bytes)));
  TEST_ASSERT_EQUAL_UINT(sizeof(second_bytes), fixture.second.serial.write(second_bytes, sizeof(second_bytes)));

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 0);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 0);

  const std::vector<uint8_t> received = readAllSerialBytes(fixture.third.serial);
  TEST_ASSERT_EQUAL_UINT(2, fixture.bus.transmissions().size());
  TEST_ASSERT_FALSE(fixture.bus.transmissions()[0].collided);
  TEST_ASSERT_TRUE(fixture.bus.transmissions()[1].collided);
  TEST_ASSERT_EQUAL_UINT(sizeof(second_bytes), received.size());
  TEST_ASSERT_NOT_EQUAL(first_bytes[0], received[0]);
  TEST_ASSERT_NOT_EQUAL(second_bytes[0], received[0]);
  TEST_ASSERT_FALSE(bytesEqual(first_bytes, received.data(), received.size()));
  TEST_ASSERT_FALSE(bytesEqual(second_bytes, received.data(), received.size()));
  TEST_ASSERT_EQUAL_UINT8(second_bytes[3], received[3]);
  TEST_ASSERT_EQUAL_UINT8(second_bytes[4], received[4]);
}

void test_staggered_writes_preserve_clean_prefix_and_tail_around_overlap(void) {
  ThreeNodeFixture fixture;
  static const uint8_t first_bytes[] = {0x7EU, 0x11U, 0x22U, 0x33U, 0x44U};
  static const uint8_t second_bytes[] = {0x7EU, 0x99U};

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 1);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 1);

  TEST_ASSERT_EQUAL_UINT(sizeof(first_bytes), fixture.first.serial.write(first_bytes, sizeof(first_bytes)));
  fixture.advance(2U);
  TEST_ASSERT_EQUAL_UINT(sizeof(second_bytes), fixture.second.serial.write(second_bytes, sizeof(second_bytes)));

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 0);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 0);

  const std::vector<uint8_t> received = readAllSerialBytes(fixture.third.serial);
  TEST_ASSERT_EQUAL_UINT(2, fixture.bus.transmissions().size());
  TEST_ASSERT_TRUE(fixture.bus.transmissions()[1].collided);
  TEST_ASSERT_EQUAL_UINT(sizeof(first_bytes), received.size());
  TEST_ASSERT_EQUAL_UINT8(first_bytes[0], received[0]);
  TEST_ASSERT_EQUAL_UINT8(first_bytes[1], received[1]);
  TEST_ASSERT_NOT_EQUAL(first_bytes[2], received[2]);
  TEST_ASSERT_NOT_EQUAL(second_bytes[0], received[2]);
  TEST_ASSERT_NOT_EQUAL(first_bytes[3], received[3]);
  TEST_ASSERT_NOT_EQUAL(second_bytes[1], received[3]);
  TEST_ASSERT_EQUAL_UINT8(first_bytes[4], received[4]);
}

void test_colliding_sender_view_is_rewritten_to_match_bus_overlap(void) {
  ThreeNodeFixture fixture;
  static const uint8_t first_bytes[] = {0x7EU, 0x11U, 0x22U, 0x33U, 0x44U};
  static const uint8_t second_bytes[] = {0x7EU, 0x99U};

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 1);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 1);

  TEST_ASSERT_EQUAL_UINT(sizeof(first_bytes), fixture.first.serial.write(first_bytes, sizeof(first_bytes)));
  fixture.advance(2U);
  TEST_ASSERT_EQUAL_UINT(sizeof(second_bytes), fixture.second.serial.write(second_bytes, sizeof(second_bytes)));

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 0);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 0);

  const std::vector<uint8_t> sender_view = readAllSerialBytes(fixture.first.serial);
  const std::vector<uint8_t> observer_view = readAllSerialBytes(fixture.third.serial);
  TEST_ASSERT_EQUAL_UINT(observer_view.size(), sender_view.size());
  TEST_ASSERT_TRUE(bytesEqual(observer_view.data(), sender_view.data(), observer_view.size()));
}

void test_collided_valid_frames_do_not_decode_into_a_packet(void) {
  ThreeNodeFixture fixture;
  TestFrameSpec first_frame;
  TestFrameSpec second_frame;

  first_frame.source = 1;
  first_frame.destination = 3;
  first_frame.payload.assign({'c', 'o', 'l'});
  first_frame.declared_length = static_cast<uint16_t>(first_frame.payload.size());

  second_frame.source = 2;
  second_frame.destination = 3;
  second_frame.payload.assign({'l', 'i', 'd', 'e'});
  second_frame.declared_length = static_cast<uint16_t>(second_frame.payload.size());

  const std::vector<uint8_t> first_wire = buildEncodedFrame(first_frame);
  const std::vector<uint8_t> second_wire = buildEncodedFrame(second_frame);

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 1);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 1);

  TEST_ASSERT_EQUAL_UINT(first_wire.size(), fixture.first.serial.write(first_wire.data(), first_wire.size()));
  TEST_ASSERT_EQUAL_UINT(second_wire.size(), fixture.second.serial.write(second_wire.data(), second_wire.size()));

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 0);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 0);

  fixture.third.bus.poll();
  TEST_ASSERT_EQUAL_UINT(2, fixture.bus.transmissions().size());
  TEST_ASSERT_TRUE(fixture.bus.transmissions()[1].collided);
  TEST_ASSERT_EQUAL_INT(0, fixture.third.bus.available());
}

void test_next_valid_delimiter_recovers_after_offset_collision(void) {
  ThreeNodeFixture fixture;
  TestFrameSpec first_frame;
  TestFrameSpec second_frame;
  TestPanBusT::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};
  static const uint8_t recovery_payload[] = {'o', 'k'};

  first_frame.source = 1;
  first_frame.destination = 3;
  first_frame.payload.assign({'b', 'a', 'd', '1'});
  first_frame.declared_length = static_cast<uint16_t>(first_frame.payload.size());

  second_frame.source = 2;
  second_frame.destination = 3;
  second_frame.payload.assign({'b', 'a', 'd', '2'});
  second_frame.declared_length = static_cast<uint16_t>(second_frame.payload.size());

  const std::vector<uint8_t> first_wire = buildEncodedFrame(first_frame);
  const std::vector<uint8_t> second_wire = buildEncodedFrame(second_frame);

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 1);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 1);

  TEST_ASSERT_EQUAL_UINT(first_wire.size(), fixture.first.serial.write(first_wire.data(), first_wire.size()));
  fixture.advance(1U);
  TEST_ASSERT_EQUAL_UINT(second_wire.size(), fixture.second.serial.write(second_wire.data(), second_wire.size()));

  TestRuntime::writePin(fixture.first.serial.driverEnablePin(), 0);
  TestRuntime::writePin(fixture.second.serial.driverEnablePin(), 0);

  fixture.third.bus.poll();
  TEST_ASSERT_EQUAL_INT(0, fixture.third.bus.available());

  TEST_ASSERT_TRUE(fixture.first.bus.send(3, recovery_payload, sizeof(recovery_payload)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(recovery_payload)), fixture.third.bus.available());
  TEST_ASSERT_TRUE(fixture.third.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(recovery_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(recovery_payload, output, sizeof(recovery_payload));
}

void test_overlapping_transmit_attempts_defer_and_deliver_one_frame_at_a_time(void) {
  ThreeNodeFixture fixture;
  static const uint8_t first_payload[] = {'f', 'i', 'r', 's', 't'};
  static const uint8_t second_payload[] = {'s', 'e', 'c', 'o', 'n', 'd'};
  TestPanBusT::PacketView result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};
  bool second_attempt_started = false;
  bool second_send_result = false;

  TestRuntime::queueRandom(0);
  TestRuntime::queueRandom(0);
  TestRuntime::scheduleAt(500U, [&fixture, &second_attempt_started, &second_send_result]() {
    second_attempt_started = true;
    second_send_result = fixture.second.bus.send(3, second_payload, sizeof(second_payload));
  });

  TEST_ASSERT_TRUE(fixture.first.bus.send(3, first_payload, sizeof(first_payload)));
  TEST_ASSERT_TRUE(second_attempt_started);
  TEST_ASSERT_TRUE(second_send_result);
  TEST_ASSERT_EQUAL_UINT(2, fixture.bus.transmissions().size());
  TEST_ASSERT_EQUAL_UINT(fixture.first.serial.endpointIndex(), fixture.bus.transmissions()[0].sender_index);
  TEST_ASSERT_EQUAL_UINT(fixture.second.serial.endpointIndex(), fixture.bus.transmissions()[1].sender_index);
  TEST_ASSERT_TRUE(fixture.bus.transmissions()[1].time_us > fixture.bus.transmissions()[0].time_us);

  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(first_payload)), fixture.third.bus.available());
  TEST_ASSERT_TRUE(fixture.third.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(first_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(first_payload, output, sizeof(first_payload));

  memset(output, 0, sizeof(output));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(second_payload)), fixture.third.bus.available());
  TEST_ASSERT_TRUE(fixture.third.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(sizeof(second_payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_payload, output, sizeof(second_payload));
}

void test_three_contending_senders_serialize_without_duplicate_delivery(void) {
  FourNodeFixture fixture;
  static const uint8_t first_payload[] = {'a', '1'};
  static const uint8_t second_payload[] = {'b', '2'};
  static const uint8_t third_payload[] = {'c', '3'};
  bool second_send_result = false;
  bool third_send_result = false;
  TestFrameSpec first_frame;
  TestFrameSpec second_frame;
  TestFrameSpec third_frame;
  std::vector<uint8_t> expected_wire_bytes;

  TestRuntime::queueRandom(0);
  TestRuntime::queueRandom(0);
  TestRuntime::queueRandom(0);
  TestRuntime::scheduleAt(500U, [&fixture, &second_send_result]() {
    second_send_result = fixture.second.bus.send(1, second_payload, sizeof(second_payload));
  });
  TestRuntime::scheduleAt(1000U, [&fixture, &third_send_result]() {
    third_send_result = fixture.third.bus.send(2, third_payload, sizeof(third_payload));
  });

  TEST_ASSERT_TRUE(fixture.first.bus.send(4, first_payload, sizeof(first_payload)));
  TEST_ASSERT_TRUE(second_send_result);
  TEST_ASSERT_TRUE(third_send_result);
  TEST_ASSERT_EQUAL_UINT(3, fixture.bus.transmissions().size());
  TEST_ASSERT_FALSE(fixture.bus.transmissions()[0].collided);
  TEST_ASSERT_FALSE(fixture.bus.transmissions()[1].collided);
  TEST_ASSERT_FALSE(fixture.bus.transmissions()[2].collided);

  first_frame.source = 1;
  first_frame.destination = 4;
  first_frame.payload.assign(first_payload, first_payload + sizeof(first_payload));
  first_frame.declared_length = static_cast<uint16_t>(first_frame.payload.size());

  second_frame.source = 2;
  second_frame.destination = 1;
  second_frame.payload.assign(second_payload, second_payload + sizeof(second_payload));
  second_frame.declared_length = static_cast<uint16_t>(second_frame.payload.size());

  third_frame.source = 3;
  third_frame.destination = 2;
  third_frame.payload.assign(third_payload, third_payload + sizeof(third_payload));
  third_frame.declared_length = static_cast<uint16_t>(third_frame.payload.size());

  expected_wire_bytes = buildEncodedFrame(first_frame);
  {
    const std::vector<uint8_t> second_wire = buildEncodedFrame(second_frame);
    const std::vector<uint8_t> third_wire = buildEncodedFrame(third_frame);
    expected_wire_bytes.insert(expected_wire_bytes.end(), second_wire.begin(), second_wire.end());
    expected_wire_bytes.insert(expected_wire_bytes.end(), third_wire.begin(), third_wire.end());
  }

  const std::vector<uint8_t> sniffed_wire_bytes = readAllSerialBytes(fixture.fourth.serial);
  TEST_ASSERT_EQUAL_UINT(expected_wire_bytes.size(), sniffed_wire_bytes.size());
  TEST_ASSERT_TRUE(bytesEqual(expected_wire_bytes.data(), sniffed_wire_bytes.data(), sniffed_wire_bytes.size()));
}

}  // namespace

void run_panbus_channel_tests() {
  RUN_TEST(test_send_fails_when_idle_window_never_opens);
  RUN_TEST(test_send_retries_after_backoff_interruption);
  RUN_TEST(test_retry_exhaustion_returns_failure_after_repeated_interference);
  RUN_TEST(test_backoff_growth_uses_expected_contention_windows);
  RUN_TEST(test_busy_receiver_during_backoff_prevents_immediate_transmit);
  RUN_TEST(test_partial_write_failure_returns_false_and_releases_driver);
  RUN_TEST(test_queue_send_flushes_one_encoded_frame);
  RUN_TEST(test_queued_frames_flush_in_fifo_order_and_keep_echo_with_pending_tail);
  RUN_TEST(test_queue_send_accepts_public_packet_type);
  RUN_TEST(test_queue_send_fails_when_frame_queue_is_full);
  RUN_TEST(test_queue_send_can_use_drop_oldest_full_policy);
  RUN_TEST(test_queued_flush_retries_after_backoff_and_preserves_following_frame);
  RUN_TEST(test_queued_flush_partial_write_discards_failed_frame_and_keeps_tail);
  RUN_TEST(test_custom_lock_provider_acquires_guard_for_transmit_paths);
  RUN_TEST(test_transmit_paths_do_not_progress_when_lock_is_not_acquired);
  RUN_TEST(test_sender_serial_receives_its_own_wire_bytes);
  RUN_TEST(test_simultaneous_writes_corrupt_shared_bus_bytes);
  RUN_TEST(test_staggered_writes_preserve_clean_prefix_and_tail_around_overlap);
  RUN_TEST(test_colliding_sender_view_is_rewritten_to_match_bus_overlap);
  RUN_TEST(test_collided_valid_frames_do_not_decode_into_a_packet);
  RUN_TEST(test_next_valid_delimiter_recovers_after_offset_collision);
  RUN_TEST(test_overlapping_transmit_attempts_defer_and_deliver_one_frame_at_a_time);
  RUN_TEST(test_three_contending_senders_serialize_without_duplicate_delivery);
}
