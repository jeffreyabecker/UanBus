#pragma once

#include <cstddef>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <type_traits>
#include <stdint.h>
#include <utility>
#include <vector>

#include "PanBusDiscovery.h"
#include "PanBusRingBuffer.h"
#include "PanBusT.h"

struct PinWriteEvent {
  uint32_t time_us;
  int pin;
  int value;
};

struct RandomCallEvent {
  long upper_bound;
  long returned_value;
};

class TestRuntime {
 public:
  static void reset();
  static uint32_t now();
  static uint32_t nowAndAdvance();
  static void advance(uint32_t duration_us);
  static void queueRandom(long value);
  static long consumeRandom(long upper_bound);
  static void recordSeed(unsigned long seed);
  static unsigned long lastSeed();
  static void writePin(int pin, int value);
  static int readPin(int pin);
  static const std::vector<PinWriteEvent>& pinHistory();
  static const std::vector<RandomCallEvent>& randomHistory();
  static void clearPinHistory();
  static void scheduleAt(uint32_t time_us, const std::function<void()>& action);
  static void runScheduled();

 private:
  struct ScheduledAction {
    uint32_t time_us;
    std::function<void()> action;
  };

  static uint32_t now_us_;
  static unsigned long last_seed_;
  static std::map<int, int> pin_levels_;
  static std::vector<PinWriteEvent> pin_history_;
  static std::vector<RandomCallEvent> random_history_;
  static std::deque<long> random_values_;
  static std::vector<ScheduledAction> scheduled_actions_;
};

class TestGpio {
 public:
  int digitalRead(int pin) { return TestRuntime::readPin(pin); }

  void digitalWrite(int pin, int value) { TestRuntime::writePin(pin, value); }

  int high() const { return 1; }

  int low() const { return 0; }

  uint32_t micros() const { return TestRuntime::nowAndAdvance(); }

  void delayMicroseconds(uint32_t duration_us) const { TestRuntime::advance(duration_us); }

  void randomSeed(unsigned long seed) const { TestRuntime::recordSeed(seed); }

  long random(long upper_bound) const { return TestRuntime::consumeRandom(upper_bound); }
};

class TestFaultInjector {
 public:
  struct ByteFlip {
    size_t index;
    uint8_t mask;
  };

  void reset();
  void limitWriteResult(size_t written_size);
  void truncateDelivery(size_t delivered_size);
  void dropByte(size_t index);
  void duplicateByte(size_t index);
  void flipByte(size_t index, uint8_t mask);
  std::vector<uint8_t> transform(const uint8_t* buffer, size_t size) const;
  size_t reportedWriteSize(size_t requested_size) const;

 private:
  size_t reported_write_size_ = std::numeric_limits<size_t>::max();
  size_t truncated_delivery_size_ = std::numeric_limits<size_t>::max();
  std::vector<size_t> dropped_indices_;
  std::vector<size_t> duplicated_indices_;
  std::vector<ByteFlip> flipped_bytes_;
};

class SimulatedBusSerial;

struct BusTransmission {
  size_t sender_index;
  uint32_t time_us;
  std::vector<uint8_t> bytes;
  bool collided;
};

struct TestFrameSpec {
  TestFrameSpec()
      : source(0),
        destination(0),
        sequence(0),
        version(1),
        declared_length(0) {}

  uint8_t source;
  uint8_t destination;
  uint8_t sequence;
  uint8_t version;
  uint16_t declared_length;
  std::vector<uint8_t> payload;
};

class SimulatedBus {
 public:
  explicit SimulatedBus(TestFaultInjector* fault_injector = NULL)
      : fault_injector_(fault_injector) {}

  size_t attach(SimulatedBusSerial* endpoint);
  size_t transmit(size_t sender_index, int driver_enable_pin, const uint8_t* buffer, size_t size);
  void injectExternal(const std::vector<uint8_t>& bytes);
  void clearTransmissions();
  const std::vector<BusTransmission>& transmissions() const;

 private:
  struct ActiveTransmission {
    size_t sender_index;
    uint32_t start_time_us;
    uint32_t end_time_us;
    std::vector<uint8_t> bytes;
  };

  void expireActiveTransmissions();
  void injectToListeners(const std::vector<uint8_t>& bytes);
  void trimActiveBytesFromListeners(size_t remaining_size);
  static std::vector<uint8_t> buildCollisionBytes(const std::vector<uint8_t>& first,
                                                  size_t first_offset,
                                                  const std::vector<uint8_t>& second,
                                                  size_t second_offset);
  static uint32_t transmissionDurationUs(size_t size);

  std::vector<SimulatedBusSerial*> endpoints_;
  std::vector<BusTransmission> transmissions_;
  std::vector<ActiveTransmission> active_transmissions_;
  TestFaultInjector* fault_injector_;
};

class SimulatedBusSerial {
 public:
  SimulatedBusSerial(SimulatedBus& bus, int driver_enable_pin);

  size_t write(const uint8_t* buffer, size_t size);
  size_t readBytes(uint8_t* buffer, size_t length);
  int available();
  void flush();
  void inject(const std::vector<uint8_t>& bytes);
  size_t endpointIndex() const;
  int driverEnablePin() const;

 private:
  friend class SimulatedBus;
  void trimReceivedSuffix(size_t size);

  SimulatedBus* bus_;
  size_t endpoint_index_;
  int driver_enable_pin_;
  std::deque<uint8_t> received_;
};

using TestPanBusT = PanBusT<115200, SimulatedBusSerial, TestGpio, uint8_t, 128, uint16_t>;

template <typename TIdentifier,
          typename TCrc,
          typename TTxQueueFullPolicy = panbus_detail::FailTxQueueFullPolicy,
          typename TLock = panbus_detail::NoopLock,
          size_t ReceiveQueueDepth = 2U,
          size_t TransmitQueueDepth = 2U>
using PanBusTestType = PanBusT<115200,
                               SimulatedBusSerial,
                               TestGpio,
                               TIdentifier,
                               128,
                               TCrc,
                               TTxQueueFullPolicy,
                               TLock,
                               ReceiveQueueDepth,
                               TransmitQueueDepth>;

struct TestNode {
  SimulatedBusSerial serial;
  TestPanBusT bus;

  TestNode(SimulatedBus& shared_bus, uint8_t node_id, int driver_enable_pin)
      : serial(shared_bus, driver_enable_pin),
        bus(node_id, serial, driver_enable_pin) {}
};

class TwoNodeFixture {
 public:
  TwoNodeFixture(uint8_t first_id = 1,
                 uint8_t second_id = 2,
                 int first_driver_enable_pin = 7,
                 int second_driver_enable_pin = 8)
      : bus(&faults),
        first(bus, first_id, first_driver_enable_pin),
        second(bus, second_id, second_driver_enable_pin) {
    reset();
  }

  void reset();
  void advance(uint32_t duration_us);

  TestFaultInjector faults;
  SimulatedBus bus;
  TestNode first;
  TestNode second;
};

class ThreeNodeFixture {
 public:
  ThreeNodeFixture(uint8_t first_id = 1,
                   uint8_t second_id = 2,
                   uint8_t third_id = 3,
                   int first_driver_enable_pin = 7,
                   int second_driver_enable_pin = 8,
                   int third_driver_enable_pin = 9)
      : bus(&faults),
        first(bus, first_id, first_driver_enable_pin),
        second(bus, second_id, second_driver_enable_pin),
        third(bus, third_id, third_driver_enable_pin) {
    reset();
  }

  void reset();
  void advance(uint32_t duration_us);

  TestFaultInjector faults;
  SimulatedBus bus;
  TestNode first;
  TestNode second;
  TestNode third;
};

class FourNodeFixture {
 public:
  FourNodeFixture(uint8_t first_id = 1,
                  uint8_t second_id = 2,
                  uint8_t third_id = 3,
                  uint8_t fourth_id = 4,
                  int first_driver_enable_pin = 7,
                  int second_driver_enable_pin = 8,
                  int third_driver_enable_pin = 9,
                  int fourth_driver_enable_pin = 10)
      : bus(&faults),
        first(bus, first_id, first_driver_enable_pin),
        second(bus, second_id, second_driver_enable_pin),
        third(bus, third_id, third_driver_enable_pin),
        fourth(bus, fourth_id, fourth_driver_enable_pin) {
    reset();
  }

  void reset();
  void advance(uint32_t duration_us);

  TestFaultInjector faults;
  SimulatedBus bus;
  TestNode first;
  TestNode second;
  TestNode third;
  TestNode fourth;
};

template <typename TIdentifier,
          typename TCrc,
          typename TTxQueueFullPolicy = panbus_detail::FailTxQueueFullPolicy,
          typename TLock = panbus_detail::NoopLock,
          size_t ReceiveQueueDepth = 2U,
          size_t TransmitQueueDepth = 2U>
struct TestNodeT {
  SimulatedBusSerial serial;
  PanBusTestType<TIdentifier,
                 TCrc,
                 TTxQueueFullPolicy,
                 TLock,
                 ReceiveQueueDepth,
                 TransmitQueueDepth>
      bus;

  TestNodeT(SimulatedBus& shared_bus, TIdentifier node_id, int driver_enable_pin)
      : serial(shared_bus, driver_enable_pin),
        bus(node_id, serial, driver_enable_pin) {}
};

template <typename TIdentifier,
          typename TCrc,
          typename TTxQueueFullPolicy = panbus_detail::FailTxQueueFullPolicy,
          typename TLock = panbus_detail::NoopLock,
          size_t ReceiveQueueDepth = 2U,
          size_t TransmitQueueDepth = 2U>
class TwoNodeFixtureT {
 public:
  TwoNodeFixtureT(TIdentifier first_id,
                  TIdentifier second_id,
                  int first_driver_enable_pin = 7,
                  int second_driver_enable_pin = 8)
      : bus(&faults),
        first(bus, first_id, first_driver_enable_pin),
        second(bus, second_id, second_driver_enable_pin) {
    reset();
  }

  void reset() {
    faults.reset();
    TestRuntime::reset();
    bus.clearTransmissions();
  }

  void advance(uint32_t duration_us) { TestRuntime::advance(duration_us); }

  TestFaultInjector faults;
  SimulatedBus bus;
  TestNodeT<TIdentifier,
            TCrc,
            TTxQueueFullPolicy,
            TLock,
            ReceiveQueueDepth,
            TransmitQueueDepth>
      first;
  TestNodeT<TIdentifier,
            TCrc,
            TTxQueueFullPolicy,
            TLock,
            ReceiveQueueDepth,
            TransmitQueueDepth>
      second;
};

template <typename TValue>
TValue readLittleEndianValue(const uint8_t* buffer) {
  using UnsignedValue = typename std::make_unsigned<TValue>::type;
  UnsignedValue value = 0;
  for (size_t index = 0; index < sizeof(TValue); ++index) {
    value |= static_cast<UnsignedValue>(buffer[index]) << (index * 8U);
  }
  return static_cast<TValue>(value);
}

std::vector<uint8_t> buildEncodedFrame(const TestFrameSpec& spec);
std::vector<uint8_t> decodeWireFrame(const std::vector<uint8_t>& encoded);
template <typename TCrc>
TCrc computeTestCrc(const uint8_t* data, size_t length) {
  const uint32_t width = static_cast<uint32_t>(sizeof(TCrc) * 8U);
  const uint64_t top_bit = 1ULL << (width - 1U);
  const uint64_t mask = (1ULL << width) - 1ULL;
  uint64_t crc = mask;

  uint64_t polynomial = 0x1021U;
  switch (sizeof(TCrc)) {
    case 1:
      polynomial = 0x07U;
      break;
    case 2:
      polynomial = 0x1021U;
      break;
    case 4:
      polynomial = 0x04C11DB7UL;
      break;
    default:
      polynomial = 0x1021U;
      break;
  }

  for (size_t index = 0; index < length; ++index) {
    crc ^= static_cast<uint64_t>(data[index]) << (width - 8U);
    for (uint8_t bit = 0; bit < 8U; ++bit) {
      if ((crc & top_bit) != 0U) {
        crc = (crc << 1U) ^ polynomial;
      } else {
        crc <<= 1U;
      }
      crc &= mask;
    }
  }

  return static_cast<TCrc>(crc & mask);
}

void scheduleExternalInjection(SimulatedBus& bus,
                               uint32_t time_us,
                               const std::vector<uint8_t>& bytes);

template <typename TBus>
void scheduleIsrByteInjection(TBus& bus,
                              uint32_t start_time_us,
                              const std::vector<uint8_t>& bytes,
                              uint32_t spacing_us = 1U) {
  for (size_t index = 0; index < bytes.size(); ++index) {
    const uint8_t byte = bytes[index];
    const uint32_t time_us = start_time_us + static_cast<uint32_t>(index) * spacing_us;
    TestRuntime::scheduleAt(time_us, [&bus, byte, time_us]() {
      bus.ingestReceivedByteFromIsr(byte, time_us);
    });
  }
}

void run_panbus_transport_tests();
void run_panbus_corruption_tests();
void run_panbus_addressing_tests();
void run_panbus_receive_tests();
void run_panbus_channel_tests();
void run_panbus_format_tests();
void run_panbus_discovery_tests();
void run_panbus_ring_buffer_tests();
