#include "uanbus_test_support.h"

#include <algorithm>

namespace {

template <typename TValue>
void writeLittleEndian(uint8_t* buffer, TValue value) {
  for (size_t index = 0; index < sizeof(TValue); ++index) {
    buffer[index] = static_cast<uint8_t>(value & 0xFFU);
    value = static_cast<TValue>(value >> 8U);
  }
}

uint16_t computeCrc16(const uint8_t* data, size_t length) {
  const uint16_t polynomial = 0x1021U;
  uint16_t crc = 0xFFFFU;

  for (size_t index = 0; index < length; ++index) {
    crc ^= static_cast<uint16_t>(data[index]) << 8U;
    for (uint8_t bit = 0; bit < 8U; ++bit) {
      if ((crc & 0x8000U) != 0U) {
        crc = static_cast<uint16_t>((crc << 1U) ^ polynomial);
      } else {
        crc = static_cast<uint16_t>(crc << 1U);
      }
    }
  }

  return crc;
}

}  // namespace

uint32_t TestRuntime::now_us_ = 0;
unsigned long TestRuntime::last_seed_ = 0;
std::map<int, bool> TestRuntime::tx_levels_;
std::map<int, bool> TestRuntime::rx_levels_;
std::vector<PinWriteEvent> TestRuntime::pin_history_;
std::vector<RandomCallEvent> TestRuntime::random_history_;
std::deque<long> TestRuntime::random_values_;
std::vector<TestRuntime::ScheduledAction> TestRuntime::scheduled_actions_;

void TestRuntime::reset() {
  now_us_ = 0;
  last_seed_ = 0;
  tx_levels_.clear();
  rx_levels_.clear();
  pin_history_.clear();
  random_history_.clear();
  random_values_.clear();
  scheduled_actions_.clear();
}

uint32_t TestRuntime::now() { return now_us_; }

uint32_t TestRuntime::nowAndAdvance() {
  const uint32_t current = now_us_;
  advance(1);
  return current;
}

void TestRuntime::advance(uint32_t duration_us) {
  now_us_ += duration_us;
  runScheduled();
}

void TestRuntime::setTxState(int control_id, bool enabled) {
  tx_levels_[control_id] = enabled;
  pin_history_.push_back(PinWriteEvent{now_us_, control_id, enabled ? 1 : 0});
}

void TestRuntime::setRxState(int control_id, bool enabled) {
  rx_levels_[control_id] = enabled;
}

bool TestRuntime::txState(int control_id) {
  std::map<int, bool>::const_iterator iterator = tx_levels_.find(control_id);
  if (iterator == tx_levels_.end()) {
    return false;
  }
  return iterator->second;
}

bool TestRuntime::rxState(int control_id) {
  std::map<int, bool>::const_iterator iterator = rx_levels_.find(control_id);
  if (iterator == rx_levels_.end()) {
    return true;
  }
  return iterator->second;
}

void TestRuntime::queueRandom(long value) { random_values_.push_back(value); }

long TestRuntime::consumeRandom(long upper_bound) {
  if (upper_bound <= 0) {
    random_history_.push_back(RandomCallEvent{upper_bound, 0});
    return 0;
  }

  if (random_values_.empty()) {
    random_history_.push_back(RandomCallEvent{upper_bound, 0});
    return 0;
  }

  long value = random_values_.front();
  random_values_.pop_front();
  if (value < 0) {
    value = 0;
  }
  if (value >= upper_bound) {
    value = upper_bound - 1;
  }
  random_history_.push_back(RandomCallEvent{upper_bound, value});
  return value;
}

void TestRuntime::recordSeed(unsigned long seed) { last_seed_ = seed; }

unsigned long TestRuntime::lastSeed() { return last_seed_; }

void TestRuntime::writePin(int pin, int value) {
  const bool enabled = value != 0;
  setTxState(pin, enabled);
  setRxState(pin, !enabled);
}

int TestRuntime::readPin(int pin) {
  return txState(pin) ? 1 : 0;
}

const std::vector<PinWriteEvent>& TestRuntime::pinHistory() { return pin_history_; }

const std::vector<RandomCallEvent>& TestRuntime::randomHistory() { return random_history_; }

void TestRuntime::clearPinHistory() { pin_history_.clear(); }

void TestRuntime::scheduleAt(uint32_t time_us, const std::function<void()>& action) {
  scheduled_actions_.push_back(ScheduledAction{time_us, action});
}

void TestRuntime::runScheduled() {
  for (;;) {
    bool ran_action = false;
    for (std::vector<ScheduledAction>::iterator iterator = scheduled_actions_.begin();
         iterator != scheduled_actions_.end();
         ++iterator) {
      if (iterator->time_us <= now_us_) {
        std::function<void()> action = iterator->action;
        scheduled_actions_.erase(iterator);
        action();
        ran_action = true;
        break;
      }
    }

    if (!ran_action) {
      break;
    }
  }
}

void TestFaultInjector::reset() {
  reported_write_size_ = std::numeric_limits<size_t>::max();
  truncated_delivery_size_ = std::numeric_limits<size_t>::max();
  dropped_indices_.clear();
  duplicated_indices_.clear();
  flipped_bytes_.clear();
}

void TestFaultInjector::limitWriteResult(size_t written_size) {
  reported_write_size_ = written_size;
}

void TestFaultInjector::truncateDelivery(size_t delivered_size) {
  truncated_delivery_size_ = delivered_size;
}

void TestFaultInjector::dropByte(size_t index) { dropped_indices_.push_back(index); }

void TestFaultInjector::duplicateByte(size_t index) { duplicated_indices_.push_back(index); }

void TestFaultInjector::flipByte(size_t index, uint8_t mask) {
  flipped_bytes_.push_back(ByteFlip{index, mask});
}

std::vector<uint8_t> TestFaultInjector::transform(const uint8_t* buffer, size_t size) const {
  const size_t bounded_size =
      size < truncated_delivery_size_ ? size : truncated_delivery_size_;
  std::vector<uint8_t> result;
  result.reserve(bounded_size * 2U);

  for (size_t index = 0; index < bounded_size; ++index) {
    bool drop_byte = false;
    for (size_t drop_index = 0; drop_index < dropped_indices_.size(); ++drop_index) {
      if (dropped_indices_[drop_index] == index) {
        drop_byte = true;
        break;
      }
    }
    if (drop_byte) {
      continue;
    }

    uint8_t value = buffer[index];
    for (size_t flip_index = 0; flip_index < flipped_bytes_.size(); ++flip_index) {
      if (flipped_bytes_[flip_index].index == index) {
        value ^= flipped_bytes_[flip_index].mask;
      }
    }

    result.push_back(value);

    for (size_t duplicate_index = 0; duplicate_index < duplicated_indices_.size(); ++duplicate_index) {
      if (duplicated_indices_[duplicate_index] == index) {
        result.push_back(value);
      }
    }
  }

  return result;
}

size_t TestFaultInjector::reportedWriteSize(size_t requested_size) const {
  return reported_write_size_ < requested_size ? reported_write_size_ : requested_size;
}

size_t SimulatedBus::attach(SimulatedBusSerial* endpoint) {
  endpoints_.push_back(endpoint);
  return endpoints_.size() - 1U;
}

void SimulatedBus::expireActiveTransmissions() {
  const uint32_t now_us = TestRuntime::now();

  for (std::vector<ActiveTransmission>::iterator iterator = active_transmissions_.begin();
       iterator != active_transmissions_.end();) {
    if (iterator->end_time_us <= now_us) {
      iterator = active_transmissions_.erase(iterator);
      continue;
    }
    ++iterator;
  }
}

void SimulatedBus::injectToListeners(const std::vector<uint8_t>& bytes) {
  for (size_t index = 0; index < endpoints_.size(); ++index) {
    if (TestRuntime::rxState(endpoints_[index]->driverEnablePin())) {
      endpoints_[index]->inject(bytes);
    }
  }
}

void SimulatedBus::trimActiveBytesFromListeners(size_t remaining_size) {
  for (size_t index = 0; index < endpoints_.size(); ++index) {
    endpoints_[index]->trimReceivedSuffix(remaining_size);
  }
}

std::vector<uint8_t> SimulatedBus::buildCollisionBytes(const std::vector<uint8_t>& first,
                                                       size_t first_offset,
                                                       const std::vector<uint8_t>& second,
                                                       size_t second_offset) {
  const size_t first_remaining = first_offset < first.size() ? first.size() - first_offset : 0U;
  const size_t second_remaining = second_offset < second.size() ? second.size() - second_offset : 0U;
  const size_t overlap_size = first_remaining < second_remaining ? first_remaining : second_remaining;
  const size_t collision_size = first_remaining > second_remaining ? first_remaining : second_remaining;
  std::vector<uint8_t> result;
  result.reserve(collision_size);

  if (collision_size == 0) {
    return result;
  }

  for (size_t index = 0; index < overlap_size; ++index) {
    uint8_t collided_value = static_cast<uint8_t>(first[first_offset + index] ^
                                                  second[second_offset + index] ^
                                                  static_cast<uint8_t>(0x5AU + (index & 0x1FU)));
    if (index == 0 || collided_value == 0x7EU) {
      collided_value ^= 0x01U;
    }
    result.push_back(collided_value);
  }

  if (first_remaining > overlap_size) {
    result.insert(result.end(),
                  first.begin() + static_cast<long>(first_offset + overlap_size),
                  first.end());
  } else if (second_remaining > overlap_size) {
    result.insert(result.end(),
                  second.begin() + static_cast<long>(second_offset + overlap_size),
                  second.end());
  }

  return result;
}

uint32_t SimulatedBus::transmissionDurationUs(size_t size) {
  return static_cast<uint32_t>(size);
}

size_t SimulatedBus::transmit(size_t sender_index,
                              int driver_enable_pin,
                              const uint8_t* buffer,
                              size_t size) {
  if (!TestRuntime::txState(driver_enable_pin)) {
    return 0;
  }

  std::vector<uint8_t> delivered_bytes;
  if (fault_injector_ != NULL) {
    delivered_bytes = fault_injector_->transform(buffer, size);
  } else {
    delivered_bytes.assign(buffer, buffer + size);
  }

  expireActiveTransmissions();

  const uint32_t now_us = TestRuntime::now();
  std::vector<size_t> overlapping_indices;
  for (size_t index = 0; index < active_transmissions_.size(); ++index) {
    if (active_transmissions_[index].sender_index == sender_index) {
      continue;
    }
    if (active_transmissions_[index].end_time_us > now_us) {
      overlapping_indices.push_back(index);
    }
  }

  if (!overlapping_indices.empty()) {
    std::vector<uint8_t> collision_bytes = delivered_bytes;

    for (size_t overlap_index = 0; overlap_index < overlapping_indices.size(); ++overlap_index) {
      const ActiveTransmission& overlapping = active_transmissions_[overlapping_indices[overlap_index]];
      const uint32_t elapsed_us = now_us > overlapping.start_time_us
                                      ? now_us - overlapping.start_time_us
                                      : 0U;
      size_t visible_bytes = static_cast<size_t>(elapsed_us);
      if (visible_bytes > overlapping.bytes.size()) {
        visible_bytes = overlapping.bytes.size();
      }
      trimActiveBytesFromListeners(overlapping.bytes.size() - visible_bytes);
      collision_bytes = buildCollisionBytes(overlapping.bytes, visible_bytes, collision_bytes, 0U);
    }

    for (size_t overlap_index = overlapping_indices.size(); overlap_index > 0; --overlap_index) {
      active_transmissions_.erase(active_transmissions_.begin() + static_cast<long>(overlapping_indices[overlap_index - 1U]));
    }

    transmissions_.push_back(BusTransmission{sender_index, now_us, collision_bytes, true});
    injectToListeners(collision_bytes);
    active_transmissions_.push_back(ActiveTransmission{static_cast<size_t>(-1),
                               now_us,
                                                       now_us + transmissionDurationUs(collision_bytes.size()),
                                                       collision_bytes});

    if (fault_injector_ != NULL) {
      return fault_injector_->reportedWriteSize(size);
    }

    return size;
  }

  transmissions_.push_back(BusTransmission{sender_index, now_us, delivered_bytes, false});
  injectToListeners(delivered_bytes);
  active_transmissions_.push_back(ActiveTransmission{sender_index,
                                                     now_us,
                                                     now_us + transmissionDurationUs(delivered_bytes.size()),
                                                     delivered_bytes});

  if (fault_injector_ != NULL) {
    return fault_injector_->reportedWriteSize(size);
  }

  return size;
}

void SimulatedBus::injectExternal(const std::vector<uint8_t>& bytes) {
  transmissions_.push_back(BusTransmission{static_cast<size_t>(-1), TestRuntime::now(), bytes, false});
  for (size_t index = 0; index < endpoints_.size(); ++index) {
    if (TestRuntime::rxState(endpoints_[index]->driverEnablePin())) {
      endpoints_[index]->inject(bytes);
    }
  }
}

void SimulatedBus::clearTransmissions() {
  transmissions_.clear();
  active_transmissions_.clear();
}

const std::vector<BusTransmission>& SimulatedBus::transmissions() const {
  return transmissions_;
}

SimulatedBusSerial::SimulatedBusSerial(SimulatedBus& bus, int driver_enable_pin)
    : bus_(&bus),
      endpoint_index_(bus.attach(this)),
      driver_enable_pin_(driver_enable_pin) {}

size_t SimulatedBusSerial::write(const uint8_t* buffer, size_t size) {
  return bus_->transmit(endpoint_index_, driver_enable_pin_, buffer, size);
}

size_t SimulatedBusSerial::readBytes(uint8_t* buffer, size_t length) {
  size_t count = 0;
  while (count < length && !received_.empty()) {
    buffer[count++] = received_.front();
    received_.pop_front();
  }
  return count;
}

int SimulatedBusSerial::available() { return static_cast<int>(received_.size()); }

void SimulatedBusSerial::flush() {}

void SimulatedBusSerial::inject(const std::vector<uint8_t>& bytes) {
  received_.insert(received_.end(), bytes.begin(), bytes.end());
}

void SimulatedBusSerial::trimReceivedSuffix(size_t size) {
  while (size != 0 && !received_.empty()) {
    received_.pop_back();
    --size;
  }
}

size_t SimulatedBusSerial::endpointIndex() const { return endpoint_index_; }

int SimulatedBusSerial::driverEnablePin() const { return driver_enable_pin_; }

void TwoNodeFixture::reset() {
  faults.reset();
  TestRuntime::reset();
  bus.clearTransmissions();
}

void TwoNodeFixture::advance(uint32_t duration_us) { TestRuntime::advance(duration_us); }

void ThreeNodeFixture::reset() {
  faults.reset();
  TestRuntime::reset();
  bus.clearTransmissions();
}

void ThreeNodeFixture::advance(uint32_t duration_us) { TestRuntime::advance(duration_us); }

void FourNodeFixture::reset() {
  faults.reset();
  TestRuntime::reset();
  bus.clearTransmissions();
}

void FourNodeFixture::advance(uint32_t duration_us) { TestRuntime::advance(duration_us); }

std::vector<uint8_t> buildEncodedFrame(const TestFrameSpec& spec) {
  const size_t header_size = sizeof(uint16_t) + sizeof(uint8_t) + sizeof(uint8_t) + sizeof(uint16_t);
  const size_t raw_size = header_size + spec.payload.size() + sizeof(uint16_t);
  std::vector<uint8_t> raw(raw_size);
  size_t offset = 0;
  writeLittleEndian<uint16_t>(&raw[offset], spec.control);
  offset += sizeof(uint16_t);
  raw[offset++] = spec.source;
  raw[offset++] = spec.destination;
  writeLittleEndian<uint16_t>(&raw[offset], spec.declared_length);
  offset += sizeof(uint16_t);

  if (!spec.payload.empty()) {
    std::copy(spec.payload.begin(), spec.payload.end(), raw.begin() + static_cast<long>(offset));
    offset += spec.payload.size();
  }

  const uint16_t crc = computeCrc16(raw.data(), offset);
  writeLittleEndian<uint16_t>(&raw[offset], crc);

  std::vector<uint8_t> encoded;
  encoded.reserve(1U + raw.size() * 2U);
  encoded.push_back(0x7EU);

  for (size_t index = 0; index < raw.size(); ++index) {
    const uint8_t value = raw[index];
    if (value == 0x7EU || value == 0x7DU) {
      encoded.push_back(0x7DU);
      encoded.push_back(static_cast<uint8_t>(value ^ 0x20U));
    } else {
      encoded.push_back(value);
    }
  }

  return encoded;
}

std::vector<uint8_t> decodeWireFrame(const std::vector<uint8_t>& encoded) {
  std::vector<uint8_t> raw;
  bool escaping = false;

  for (size_t index = 0; index < encoded.size(); ++index) {
    const uint8_t value = encoded[index];
    if (index == 0 && value == 0x7EU) {
      continue;
    }

    if (escaping) {
      raw.push_back(static_cast<uint8_t>(value ^ 0x20U));
      escaping = false;
      continue;
    }

    if (value == 0x7DU) {
      escaping = true;
      continue;
    }

    raw.push_back(value);
  }

  return raw;
}

void scheduleExternalInjection(SimulatedBus& bus,
                               uint32_t time_us,
                               const std::vector<uint8_t>& bytes) {
  TestRuntime::scheduleAt(time_us, [&bus, bytes]() { bus.injectExternal(bytes); });
}