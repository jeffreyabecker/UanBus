#pragma once

#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <type_traits>
#include <utility>

namespace panbus_detail
{
    struct NoopLockGuard
    {
        NoopLockGuard() {}

        ~NoopLockGuard() {}

        bool acquired() const { return true; }

        NoopLockGuard(const NoopLockGuard &) = delete;
        NoopLockGuard &operator=(const NoopLockGuard &) = delete;
        NoopLockGuard(NoopLockGuard &&) {}
        NoopLockGuard &operator=(NoopLockGuard &&) = delete;
    };

    struct NoopLock
    {
        NoopLockGuard lock() { return NoopLockGuard(); }
    };

    struct FailTxQueueFullPolicy
    {
        template <typename TQueue, typename TFrame>
        static bool onFull(TQueue &, const TFrame &)
        {
            return false;
        }
    };

    struct DropOldestTxQueueFullPolicy
    {
        template <typename TQueue, typename TFrame>
        static bool onFull(TQueue &queue, const TFrame &frame)
        {
            TFrame dropped_frame;
            if (!queue.pop(dropped_frame))
            {
                return false;
            }

            return queue.push(frame);
        }
    };

    template <typename T, typename = void>
    struct HasSerialWrite : std::false_type
    {
    };

    template <typename T>
    struct HasSerialWrite<T,
                          std::void_t<decltype(std::declval<T &>().write(
                              static_cast<const uint8_t *>(nullptr),
                              size_t{}))>> : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasSerialReadBytes : std::false_type
    {
    };

    template <typename T>
    struct HasSerialReadBytes<T,
                              std::void_t<decltype(std::declval<T &>().readBytes(
                                  static_cast<uint8_t *>(nullptr),
                                  size_t{}))>> : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasSerialAvailable : std::false_type
    {
    };

    template <typename T>
    struct HasSerialAvailable<T,
                              std::void_t<decltype(std::declval<T &>().available())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasDigitalRead : std::false_type
    {
    };

    template <typename T>
    struct HasDigitalRead<T,
                          std::void_t<decltype(std::declval<T &>().digitalRead(int{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasDigitalWritePinValue : std::false_type
    {
    };

    template <typename T>
    struct HasDigitalWritePinValue<
        T,
        std::void_t<decltype(std::declval<T &>().digitalWrite(int{}, int{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasDigitalWriteValue : std::false_type
    {
    };

    template <typename T>
    struct HasDigitalWriteValue<T,
                                std::void_t<decltype(std::declval<T &>().digitalWrite(int{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasHigh : std::false_type
    {
    };

    template <typename T>
    struct HasHigh<T, std::void_t<decltype(std::declval<const T &>().high())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasLow : std::false_type
    {
    };

    template <typename T>
    struct HasLow<T, std::void_t<decltype(std::declval<const T &>().low())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasMicros : std::false_type
    {
    };

    template <typename T>
    struct HasMicros<T, std::void_t<decltype(std::declval<const T &>().micros())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasDelayMicroseconds : std::false_type
    {
    };

    template <typename T>
    struct HasDelayMicroseconds<
        T,
        std::void_t<decltype(std::declval<const T &>().delayMicroseconds(uint32_t{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasRandomSeed : std::false_type
    {
    };

    template <typename T>
    struct HasRandomSeed<T,
                         std::void_t<decltype(std::declval<const T &>().randomSeed(
                             static_cast<unsigned long>(0)))>> : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasRandom : std::false_type
    {
    };

    template <typename T>
    struct HasRandom<T,
                     std::void_t<decltype(std::declval<const T &>().random(long{}))>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct LockResultType
    {
    };

    template <typename T>
    struct LockResultType<T, std::void_t<decltype(std::declval<T &>().lock())>>
    {
        using type = decltype(std::declval<T &>().lock());
    };

    template <typename T, typename = void>
    struct HasValidLockGuard : std::false_type
    {
    };

    template <typename T>
    struct HasValidLockGuard<T, std::void_t<typename LockResultType<T>::type>>
        : std::integral_constant<bool,
                                 !std::is_void<typename LockResultType<T>::type>::value &&
                                     !std::is_reference<typename LockResultType<T>::type>::value &&
                                     std::is_destructible<typename LockResultType<T>::type>::value &&
                                     std::is_same<bool,
                                                  decltype(std::declval<const typename LockResultType<T>::type &>().acquired())>::value>
    {
    };

    template <typename TSerial,
              typename TGPIO,
              typename TIdentifier,
              size_t MTU,
              uint32_t SerialBaudRate,
              typename TCrc,
              typename TLock>
    struct IsValidPanBusConfig
        : std::integral_constant<
              bool,
              (MTU - (1U + 1U + sizeof(TIdentifier) + sizeof(TIdentifier) +
                      sizeof(uint16_t) + sizeof(TCrc)) <=
               static_cast<size_t>(std::numeric_limits<int>::max())) &&
                  HasSerialWrite<TSerial>::value &&
                  HasSerialReadBytes<TSerial>::value &&
                  HasSerialAvailable<TSerial>::value &&
                  !std::is_same<TGPIO, void>::value &&
                  std::is_copy_constructible<TGPIO>::value &&
                  std::is_copy_assignable<TGPIO>::value &&
                  std::is_default_constructible<TGPIO>::value &&
                  HasDigitalRead<TGPIO>::value &&
                  (HasDigitalWritePinValue<TGPIO>::value ||
                   HasDigitalWriteValue<TGPIO>::value) &&
                  HasHigh<TGPIO>::value &&
                  HasLow<TGPIO>::value &&
                  HasMicros<TGPIO>::value &&
                  HasDelayMicroseconds<TGPIO>::value &&
                  HasRandomSeed<TGPIO>::value &&
                  HasRandom<TGPIO>::value &&
                  std::is_default_constructible<TLock>::value &&
                  HasValidLockGuard<TLock>::value &&
                  std::is_integral<TIdentifier>::value &&
                  std::is_unsigned<TIdentifier>::value &&
                  std::is_integral<TCrc>::value &&
                  std::is_unsigned<TCrc>::value &&
                  (sizeof(TCrc) <= 4U) &&
                  (SerialBaudRate > 0U) &&
                  (MTU > (1U + 1U + sizeof(TIdentifier) + sizeof(TIdentifier) +
                          sizeof(uint16_t) + sizeof(TCrc)))>
    {
    };
} // namespace panbus_detail