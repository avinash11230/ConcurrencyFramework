#pragma once

#include <atomic>
#include <vector>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <optional>

// This spaces out our variables in memory so the CPU doesn't get confused (False Sharing)
#ifdef __cpp_lib_hardware_interference_size
    constexpr size_t CACHE_LINE_SIZE = std::hardware_destructive_interference_size;
#else
    constexpr size_t CACHE_LINE_SIZE = 64;
#endif

template<typename T>
class VyukovMPMCQueue {
private:
    struct alignas(CACHE_LINE_SIZE) Cell {
        std::atomic<size_t> sequence;
        T data;
    };

    const size_t buffer_mask;
    Cell* const buffer;

    alignas(CACHE_LINE_SIZE) std::atomic<size_t> enqueue_pos;
    alignas(CACHE_LINE_SIZE) std::atomic<size_t> dequeue_pos;

public:
    explicit VyukovMPMCQueue(size_t capacity) : 
        buffer_mask(capacity - 1), 
        buffer(new Cell[capacity]) 
    {
        if (capacity < 2 || (capacity & (capacity - 1)) != 0) {
            throw std::invalid_argument("Capacity must be a power of 2");
        }
        for (size_t i = 0; i < capacity; ++i) {
            buffer[i].sequence.store(i, std::memory_order_relaxed);
        }
        enqueue_pos.store(0, std::memory_order_relaxed);
        dequeue_pos.store(0, std::memory_order_relaxed);
    }

    ~VyukovMPMCQueue() { delete[] buffer; }

    bool try_push(T data) {
        Cell* cell;
        size_t pos = enqueue_pos.load(std::memory_order_relaxed);
        for (;;) {
            cell = &buffer[pos & buffer_mask];
            size_t seq = cell->sequence.load(std::memory_order_acquire);
            intptr_t diff = static_cast<intptr_t>(seq) - static_cast<intptr_t>(pos);
            
            if (diff == 0) {
                if (enqueue_pos.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) break;
            } else if (diff < 0) {
                return false; // Queue full
            } else {
                pos = enqueue_pos.load(std::memory_order_relaxed);
            }
        }
        cell->data = std::move(data);
        cell->sequence.store(pos + 1, std::memory_order_release);
        return true;
    }

    bool try_pop(T& result) {
        Cell* cell;
        size_t pos = dequeue_pos.load(std::memory_order_relaxed);
        for (;;) {
            cell = &buffer[pos & buffer_mask];
            size_t seq = cell->sequence.load(std::memory_order_acquire);
            intptr_t diff = static_cast<intptr_t>(seq) - static_cast<intptr_t>(pos + 1);

            if (diff == 0) {
                if (dequeue_pos.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) break;
            } else if (diff < 0) {
                return false; // Queue empty
            } else {
                pos = dequeue_pos.load(std::memory_order_relaxed);
            }
        }
        result = std::move(cell->data);
        cell->sequence.store(pos + buffer_mask + 1, std::memory_order_release);
        return true;
    }
};