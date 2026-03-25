#pragma once

#include <stddef.h>

template <typename TValue, size_t Capacity>
class PanBusRingBuffer
{
public:
    static_assert(Capacity > 0, "PanBusRingBuffer capacity must be greater than zero");

    PanBusRingBuffer()
        : head_(0),
          tail_(0),
          size_(0)
    {
    }

    static constexpr size_t capacity() { return Capacity; }

    size_t size() const { return size_; }

    bool empty() const { return size_ == 0; }

    bool full() const { return size_ == Capacity; }

    void clear()
    {
        head_ = 0;
        tail_ = 0;
        size_ = 0;
    }

    bool push(const TValue &value)
    {
        if (full())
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

private:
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
};