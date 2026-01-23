#pragma once

#include <vector>
#include <atomic>
#include <mutex>

namespace avrt {

// Lock-free single-producer single-consumer ring buffer
template<typename T>
class RingBuffer {
public:
    explicit RingBuffer(size_t capacity) 
        : m_buffer(capacity)
        , m_capacity(capacity)
        , m_head(0)
        , m_tail(0)
    {}
    
    // Push a single item (producer)
    bool push(const T& item) {
        size_t head = m_head.load(std::memory_order_relaxed);
        size_t nextHead = (head + 1) % m_capacity;
        
        if (nextHead == m_tail.load(std::memory_order_acquire)) {
            return false;  // Buffer full
        }
        
        m_buffer[head] = item;
        m_head.store(nextHead, std::memory_order_release);
        return true;
    }
    
    // Pop a single item (consumer)
    bool pop(T& item) {
        size_t tail = m_tail.load(std::memory_order_relaxed);
        
        if (tail == m_head.load(std::memory_order_acquire)) {
            return false;  // Buffer empty
        }
        
        item = m_buffer[tail];
        m_tail.store((tail + 1) % m_capacity, std::memory_order_release);
        return true;
    }
    
    // Push multiple items
    size_t pushBulk(const T* items, size_t count) {
        size_t pushed = 0;
        for (size_t i = 0; i < count; ++i) {
            if (!push(items[i])) break;
            ++pushed;
        }
        return pushed;
    }
    
    // Pop multiple items
    size_t popBulk(T* items, size_t maxCount) {
        size_t popped = 0;
        for (size_t i = 0; i < maxCount; ++i) {
            if (!pop(items[i])) break;
            ++popped;
        }
        return popped;
    }
    
    size_t available() const {
        size_t head = m_head.load(std::memory_order_acquire);
        size_t tail = m_tail.load(std::memory_order_acquire);
        if (head >= tail) {
            return head - tail;
        }
        return m_capacity - tail + head;
    }
    
    size_t freeSpace() const {
        return m_capacity - available() - 1;
    }
    
    bool isEmpty() const {
        return m_head.load(std::memory_order_acquire) == 
               m_tail.load(std::memory_order_acquire);
    }
    
    bool isFull() const {
        size_t nextHead = (m_head.load(std::memory_order_acquire) + 1) % m_capacity;
        return nextHead == m_tail.load(std::memory_order_acquire);
    }
    
    void clear() {
        m_tail.store(m_head.load(std::memory_order_acquire), std::memory_order_release);
    }
    
    size_t capacity() const { return m_capacity; }

private:
    std::vector<T> m_buffer;
    size_t m_capacity;
    std::atomic<size_t> m_head;
    std::atomic<size_t> m_tail;
};

// Thread-safe ring buffer with mutex (for multi-producer/consumer)
template<typename T>
class ThreadSafeRingBuffer {
public:
    explicit ThreadSafeRingBuffer(size_t capacity) 
        : m_buffer(capacity)
        , m_capacity(capacity)
        , m_head(0)
        , m_tail(0)
    {}
    
    bool push(const T& item) {
        std::lock_guard<std::mutex> lock(m_mutex);
        size_t nextHead = (m_head + 1) % m_capacity;
        if (nextHead == m_tail) return false;
        m_buffer[m_head] = item;
        m_head = nextHead;
        return true;
    }
    
    bool pop(T& item) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_tail == m_head) return false;
        item = m_buffer[m_tail];
        m_tail = (m_tail + 1) % m_capacity;
        return true;
    }
    
    size_t available() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_head >= m_tail) return m_head - m_tail;
        return m_capacity - m_tail + m_head;
    }
    
    void clear() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_tail = m_head;
    }

private:
    std::vector<T> m_buffer;
    size_t m_capacity;
    size_t m_head;
    size_t m_tail;
    mutable std::mutex m_mutex;
};

} // namespace avrt
