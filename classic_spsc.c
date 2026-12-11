#include "classic_spsc.h"
#include <stdlib.h>

static inline bool is_power_of_two(size_t n)
{
    return (n != 0U) && ((n & (n - 1U)) == 0U);
}

bool classic_spsc_init(classic_spsc_t *q, size_t capacity)
{
    if (q == NULL) {
        return false;
    }
    if (capacity < 2 || !is_power_of_two(capacity)) {
        return false;
    }
    /* Reject sizes whose byte count would wrap size_t. */
    if (capacity > SIZE_MAX / sizeof(uint64_t)) {
        return false;
    }
    uint64_t *buf = (uint64_t*)malloc(sizeof(uint64_t) * capacity);
    if (buf == NULL) {
        return false;
    }
    atomic_init(&q->consumer.head, 0ULL);
    q->consumer.tail_shadow = 0ULL;
    atomic_init(&q->producer.tail, 0ULL);
    q->producer.head_shadow = 0ULL;
    q->config.buf = buf;
    q->config.capacity = capacity;
    q->config.mask = capacity - 1U;
    return true;
}

void classic_spsc_destroy(classic_spsc_t *q)
{
    if (q == NULL) {
        return;
    }
    free(q->config.buf);
    q->config.buf = NULL;
    q->config.capacity = 0;
    q->config.mask = 0;
}

bool classic_spsc_push(classic_spsc_t *q, uint64_t value)
{
    /* Own index: relaxed is enough, only producer writes it. */
    uint64_t tail = atomic_load_explicit(&q->producer.tail, memory_order_relaxed);
    uint64_t head_shadow = q->producer.head_shadow;
    const size_t cap = q->config.capacity;
    /* Fast path trusts the shadow; refresh only when it says full. */
    if (tail - head_shadow >= cap) {
        /* Acquire pairs with consumer release: slot is free to reuse. */
        uint64_t real_head = atomic_load_explicit(&q->consumer.head, memory_order_acquire);
        q->producer.head_shadow = real_head;
        head_shadow = real_head;
        if (tail - head_shadow >= cap) {
            return false;  /* truly full */
        }
    }
    size_t slot = (size_t)(tail & q->config.mask);
    q->config.buf[slot] = value;
    /* Release publishes the value before the tail moves. */
    atomic_store_explicit(&q->producer.tail, tail + 1ULL, memory_order_release);
    return true;
}

bool classic_spsc_pop(classic_spsc_t *q, uint64_t *out)
{
    /* Own index: relaxed is enough, only consumer writes it. */
    uint64_t head = atomic_load_explicit(&q->consumer.head, memory_order_relaxed);
    uint64_t tail_shadow = q->consumer.tail_shadow;
    /* Fast path trusts the shadow; refresh only when it says empty. */
    if (tail_shadow - head == 0U) {
        /* Acquire pairs with producer release: value is visible. */
        uint64_t real_tail = atomic_load_explicit(&q->producer.tail, memory_order_acquire);
        q->consumer.tail_shadow = real_tail;
        tail_shadow = real_tail;
        if (tail_shadow - head == 0U) {
            return false;  /* truly empty */
        }
    }
    size_t slot = (size_t)(head & q->config.mask);
    uint64_t val = q->config.buf[slot];
    *out = val;
    /* Release frees the slot only after the value is copied out. */
    atomic_store_explicit(&q->consumer.head, head + 1ULL, memory_order_release);
    return true;
}

size_t classic_spsc_capacity(const classic_spsc_t *q)
{
    if (!q) return 0;
    return q->config.capacity;
}
