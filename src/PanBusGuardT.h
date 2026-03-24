#pragma once

#include <type_traits>
#include <utility>

namespace panbus_detail
{
    template <typename T, typename = void>
    struct HasMutexLock : std::false_type
    {
    };

    template <typename T>
    struct HasMutexLock<T, std::void_t<decltype(std::declval<T &>().lock())>>
        : std::true_type
    {
    };

    template <typename T, typename = void>
    struct HasMutexUnlock : std::false_type
    {
    };

    template <typename T>
    struct HasMutexUnlock<T, std::void_t<decltype(std::declval<T &>().unlock())>>
        : std::true_type
    {
    };

    template <typename T>
    struct IsMutexLike
        : std::integral_constant<bool,
                                 HasMutexLock<T>::value &&
                                     HasMutexUnlock<T>::value>
    {
    };
} // namespace panbus_detail

struct PanBusNoOpMutex
{
    void lock() {}

    void unlock() {}
};

template <typename TMutex,
          typename std::enable_if<panbus_detail::IsMutexLike<TMutex>::value,
                                  int>::type = 0>
class PanBusGuardT
{
public:
    explicit PanBusGuardT(TMutex &mutex)
        : mutex_(mutex),
          owns_lock_(true)
    {
        mutex_.lock();
    }

    ~PanBusGuardT()
    {
        if (owns_lock_)
        {
            mutex_.unlock();
        }
    }

    PanBusGuardT(const PanBusGuardT &) = delete;
    PanBusGuardT &operator=(const PanBusGuardT &) = delete;

    PanBusGuardT(PanBusGuardT &&other) noexcept
        : mutex_(other.mutex_),
          owns_lock_(other.owns_lock_)
    {
        other.owns_lock_ = false;
    }

    PanBusGuardT &operator=(PanBusGuardT &&) = delete;

private:
    TMutex &mutex_;
    bool owns_lock_;
};