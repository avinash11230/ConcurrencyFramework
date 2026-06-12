#pragma once

#include <atomic>
#include <vector>
#include <optional>
#include <stdexcept>

template<typename T>
class ChaseLevDeque {
private:
    std::vector<T> buffer;
    const size_t buffer_mask;
    std::atomic<size_t> top;
    std::atomic<size_t> bottom;

public:
    explicit ChaseLevDeque(size_t capacity = 4096) : 
        buffer(capacity), buffer_mask(capacity - 1), top(0), bottom(0) 
    {
        if (capacity < 2 || (capacity & (capacity - 1)) != 0) {
            throw std::invalid_argument("Capacity must be a power of 2");
        }
    }

    void push(T item) {
        size_t b = bottom.load(std::memory_order_relaxed);
        size_t t = top.load(std::memory_order_acquire);
        
        if (b - t >= buffer.capacity()) throw std::runtime_error("Deque full");
        
        buffer[b & buffer_mask] = std::move(item);
        std::atomic_thread_fence(std::memory_order_release);
        bottom.store(b + 1, std::memory_order_relaxed);
    }

    std::optional<T> pop() {
        size_t b = bottom.load(std::memory_order_relaxed);
        if (b == 0) return std::nullopt; 
        
        b = b - 1;
        bottom.store(b, std::memory_order_relaxed);
        
        // Traffic light: prevent collision with thieves
        std::atomic_thread_fence(std::memory_order_seq_cst); 
        size_t t = top.load(std::memory_order_relaxed);
        
        if (t <= b) {
            T item = std::move(buffer[b & buffer_mask]);
            if (t == b) { // Last item race
                if (!top.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst, std::memory_order_relaxed)) {
                    bottom.store(b + 1, std::memory_order_relaxed);
                    return std::nullopt; // We lost to a thief
                }
                bottom.store(b + 1, std::memory_order_relaxed);
            }
            return item;
        } else {
            bottom.store(b + 1, std::memory_order_relaxed);
            return std::nullopt;
        }
    }

    std::optional<T> steal() {
        size_t t = top.load(std::memory_order_acquire);
        std::atomic_thread_fence(std::memory_order_seq_cst); // Traffic light
        size_t b = bottom.load(std::memory_order_acquire);
        
        if (t < b) {
            T item = buffer[t & buffer_mask];
            // Attempt to steal the top item
            if (top.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst, std::memory_order_relaxed)) {
                return item;
            }
        }
        return std::nullopt;
    }
};