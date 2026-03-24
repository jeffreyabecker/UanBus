#include <unity.h>

#include <type_traits>
#include <utility>

#include "PanBusGuardT.h"

namespace {

struct CountingMutex {
  int lock_count = 0;
  int unlock_count = 0;

  void lock() { ++lock_count; }

  void unlock() { ++unlock_count; }
};

struct MissingUnlockMutex {
  void lock() {}
};

template <typename TMutex, typename = void>
struct IsPanBusGuardAvailable : std::false_type {};

template <typename TMutex>
struct IsPanBusGuardAvailable<TMutex, std::void_t<PanBusGuardT<TMutex>>> : std::true_type {};

void test_no_op_mutex_is_mutex_like(void) {
  TEST_ASSERT_TRUE((panbus_detail::IsMutexLike<PanBusNoOpMutex>::value));

  PanBusNoOpMutex mutex;
  PanBusGuardT<PanBusNoOpMutex> guard(mutex);
  (void)guard;
}

void test_guard_locks_on_construction_and_unlocks_on_destruction(void) {
  CountingMutex mutex;

  {
    PanBusGuardT<CountingMutex> guard(mutex);
    TEST_ASSERT_EQUAL_INT(1, mutex.lock_count);
    TEST_ASSERT_EQUAL_INT(0, mutex.unlock_count);
  }

  TEST_ASSERT_EQUAL_INT(1, mutex.lock_count);
  TEST_ASSERT_EQUAL_INT(1, mutex.unlock_count);
}

void test_move_transfers_unlock_responsibility(void) {
  CountingMutex mutex;

  {
    PanBusGuardT<CountingMutex> first(mutex);
    PanBusGuardT<CountingMutex> second(std::move(first));
    (void)second;
  }

  TEST_ASSERT_EQUAL_INT(1, mutex.lock_count);
  TEST_ASSERT_EQUAL_INT(1, mutex.unlock_count);
}

void test_guard_sfinae_rejects_non_mutex_types(void) {
  TEST_ASSERT_TRUE((IsPanBusGuardAvailable<CountingMutex>::value));
  TEST_ASSERT_FALSE((IsPanBusGuardAvailable<MissingUnlockMutex>::value));
  TEST_ASSERT_FALSE((IsPanBusGuardAvailable<int>::value));
}

}  // namespace

void run_panbus_guard_tests() {
  RUN_TEST(test_no_op_mutex_is_mutex_like);
  RUN_TEST(test_guard_locks_on_construction_and_unlocks_on_destruction);
  RUN_TEST(test_move_transfers_unlock_responsibility);
  RUN_TEST(test_guard_sfinae_rejects_non_mutex_types);
}