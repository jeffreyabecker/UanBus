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

#include "UanBusDiscovery.h"
#include "UanBusFacadeT.h"
#include "UanBusT.h"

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
  static void setTxState(int control_id, bool enabled);
  static void setRxState(int control_id, bool enabled);
  static bool txState(int control_id);
  static bool rxState(int control_id);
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
  static std::map<int, bool> tx_levels_;
  static std::map<int, bool> rx_levels_;
  static std::vector<PinWriteEvent> pin_history_;
  static std::vector<RandomCallEvent> random_history_;
  static std::deque<long> random_values_;
  static std::vector<ScheduledAction> scheduled_actions_;
};

class TestGpio {
 public:
  explicit TestGpio(int control_id = -1) : control_id_(control_id) {}

  void setTxState(bool enabled) { TestRuntime::setTxState(control_id_, enabled); }

  void setRxState(bool enabled) { TestRuntime::setRxState(control_id_, enabled); }

  uint32_t micros() const { return TestRuntime::nowAndAdvance(); }

  void delayMicroseconds(uint32_t duration_us) const { TestRuntime::advance(duration_us); }

  void randomSeed(unsigned long seed) const { TestRuntime::recordSeed(seed); }

  long random(long upper_bound) const { return TestRuntime::consumeRandom(upper_bound); }

 private:
  int control_id_;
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

inline constexpr uint16_t makeTestControl(uint8_t version, uint16_t control_data = 0) {
  return static_cast<uint16_t>((static_cast<uint16_t>(version & 0x0FU) << 12U) |
                               (control_data & 0x0FFFU));
}

struct TestFrameSpec {
  TestFrameSpec()
      : control(makeTestControl(1)),
        source(0),
        destination(0),
        declared_length(0) {}

  uint16_t control;
  uint8_t source;
  uint8_t destination;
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

using TestUanBusT = uan::UanBusT<115200, SimulatedBusSerial, TestGpio, 128>;
using UanBusTestType = uan::UanBusT<115200, SimulatedBusSerial, TestGpio, 128>;

class TestUanBusCallbackFacade : public uan::UanBusCallbackFacadeT<TestUanBusT> {
 public:
  using Base = uan::UanBusCallbackFacadeT<TestUanBusT>;
  using Frame = typename Base::Frame;
  using ReceiveCallback = typename Base::ReceiveCallback;

  TestUanBusCallbackFacade(uint8_t node_id,
           SimulatedBusSerial& serial,
           const TestGpio& gpio)
  : Base(node_id, serial, gpio) {}
};

struct TestNode {
  SimulatedBusSerial serial;
  TestUanBusT bus;

  TestNode(SimulatedBus& shared_bus, uint8_t node_id, int driver_enable_pin)
      : serial(shared_bus, driver_enable_pin),
        bus(node_id, serial, TestGpio(driver_enable_pin)) {}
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
inline uint16_t computeTestCrc16(const uint8_t* data, size_t length) {
  uint16_t crc = 0xFFFFU;

  for (size_t index = 0; index < length; ++index) {
    crc ^= static_cast<uint16_t>(data[index]) << 8U;
    for (uint8_t bit = 0; bit < 8U; ++bit) {
      if ((crc & 0x8000U) != 0U) {
        crc = static_cast<uint16_t>((crc << 1U) ^ 0x1021U);
      } else {
        crc = static_cast<uint16_t>(crc << 1U);
      }
    }
  }

  return crc;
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

void run_uanbus_transport_tests();
void run_uanbus_corruption_tests();
void run_uanbus_addressing_tests();
void run_uanbus_receive_tests();
void run_uanbus_channel_tests();
void run_uanbus_format_tests();
void run_uanbus_facade_tests();
void run_uanbus_discovery_tests();
