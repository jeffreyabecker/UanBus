#pragma once

#include <stddef.h>

template <typename TValue, size_t Capacity>
class UanBusRingBuffer
{
public:
    static_assert(Capacity > 0, "UanBusRingBuffer capacity must be greater than zero");

    UanBusRingBuffer()
        : head_(0),
          tail_(0),
                    size_(0),
                    has_reserved_tail_(false)
    {
    }

    static constexpr size_t capacity() { return Capacity; }

    size_t size() const { return size_; }

    bool empty() const { return size_ == 0; }

    bool full() const { return size_ == Capacity; }

    bool hasReservedTail() const { return has_reserved_tail_; }

    void clear()
    {
        head_ = 0;
        tail_ = 0;
        size_ = 0;
        has_reserved_tail_ = false;
    }

    bool push(const TValue &value)
    {
        if (has_reserved_tail_ || !canWrite())
        {
            return false;
        }

        storage_[tail_] = value;
        tail_ = advance(tail_);
        ++size_;
        return true;
    }

    bool pop(TValue &value)
    {
        if (empty())
        {
            return false;
        }

        value = storage_[head_];
        head_ = advance(head_);
        --size_;
        return true;
    }

    bool peek(TValue &value) const
    {
        if (empty())
        {
            return false;
        }

        value = storage_[head_];
        return true;
    }

    bool reserveTail(TValue *&value)
    {
        if (has_reserved_tail_ || !canWrite())
        {
            value = NULL;
            return false;
        }

        has_reserved_tail_ = true;
        value = &storage_[tail_];
        return true;
    }

    bool commitReservedTail()
    {
        if (!has_reserved_tail_)
        {
            return false;
        }

        tail_ = advance(tail_);
        ++size_;
        has_reserved_tail_ = false;
        return true;
    }

    bool discardReservedTail()
    {
        if (!has_reserved_tail_)
        {
            return false;
        }

        has_reserved_tail_ = false;
        return true;
    }

private:
    bool canWrite() const
    {
        return size_ + (has_reserved_tail_ ? 1U : 0U) < Capacity;
    }

    static size_t advance(size_t index)
    {
        ++index;
        if (index == Capacity)
        {
            index = 0;
        }
        return index;
    }

    TValue storage_[Capacity];
    size_t head_;
    size_t tail_;
    size_t size_;
    bool has_reserved_tail_;
};