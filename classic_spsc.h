#ifndef CLASSIC_SPSC_H
#define CLASSIC_SPSC_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>

/* Classic lock-free SPSC ring buffer for uint64_t values.
   One producer thread, one consumer thread. Capacity must be
   a power of two, at least 2, and is fully usable. Push
   returns false when full, pop returns false when empty.
   Keep the queue object 64-byte aligned: static, stack, or
   aligned_alloc(64, sizeof(classic_spsc_t)). */

/* Each group sits on its own 64-byte cache line, so producer
   and consumer never false-share. A shadow is a cached copy
   of the other side's index. */
typedef struct {
    _Alignas(64) _Atomic uint64_t head;  /* written by consumer */
    uint64_t tail_shadow;
} spsc_consumer_t;

typedef struct {
    _Alignas(64) _Atomic uint64_t tail;  /* written by producer */
    uint64_t head_shadow;
} spsc_producer_t;

typedef struct {
    _Alignas(64) uint64_t* buf;
    size_t capacity;
    size_t mask;  /* capacity - 1, replaces modulo */
} spsc_config_t;

typedef struct {
    spsc_consumer_t consumer;
    spsc_producer_t producer;
    spsc_config_t config;
} classic_spsc_t;

bool classic_spsc_init(classic_spsc_t *q, size_t capacity);
void classic_spsc_destroy(classic_spsc_t *q);
bool classic_spsc_push(classic_spsc_t *q, uint64_t value);
bool classic_spsc_pop(classic_spsc_t *q, uint64_t *out);
size_t classic_spsc_capacity(const classic_spsc_t *q);

#endif
